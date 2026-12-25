<!-- SPDX-License-Identifier: MPL-2.0 -->
# 76 — The per-stretch set-up done on change only (landing B)

**Status, 2026-12-09: measured on unit 1 and kept (owner).** `dsp_hash` 721 cases, 0 differ. Branch `prep-on-change`,
merged into `main`; unit 1 runs its build `43B9A73E` (the workspace memo has the install). The review of the first cut found one blocking hole — a kind
change in flight let the kit path leave its slots in place behind the cache — fixed and pinned by a new case in
`tests/host/engine_slot_test.c` (§5). Landing B of the shared render path programme (owner's
direction, 2026-12-02); this record is its design, its split, its figures and its verdict, which is **smaller than the
programme estimated**: the derive this landing skips is about a quarter of `synth_prepare`, and `synth_prepare` is
about 2.8 points of one core's block, so the gain is ~1 point of a core's work at idle and on a busy song, not the 3–5 the
programme hoped for (§3).

## 1. What it does

`synth_prepare` ran, for every track and every stretch, the same small derivations whether anything had changed or not:
`synth_lfo_hz` and the LFO's fade, the LFO's resolved destination and range (`lfo_ext` -> `tp_info`), the two mod
envelopes' targets and times (`me_prepare`), the bus's level, its two sends and its pan sum (a cosine and a sine,
`prepare_bus_gains`), the character's four bytes (`bus_ch`) and the two inserts' slot numbers (`ins_tell`).

The landing keeps, per track, the bytes that set-up read — `DK_A`..`DK_D`, the contiguous ranges that hold every
parameter it reads (`TP_ENGINE .. TP_X4`, `TP_LEVEL .. TP_PAN`, `TP_I2EF .. TP_HPF`, `TP_ME0 .. NTP-1`) plus the
performance's cut, pan, sends and mute's dry bit — and compares them each stretch (`trk_key`, a word at a time: `dk_run`). A stretch
whose key did not move keeps what the last one made. The locks are not compared byte by byte: `synth_lock` is the only
writer of both tables, so it says there which parts of the set-up a lock moved (`lock_part`, §8; a generation in this
landing), and a lock that names the value it already holds moves nothing. The tempo is the LFO's rate's other input, so `s->bpm` is the last term.

The shared LFO is compared where the bus reads it — its offset on the pan, the two sends and the character's amount —
and not on the pitch, the cutoff, the resonance or the volume, which the bus's gains never see: a route there moves the
voices, not the values this cache holds.

**What still runs every stretch, whatever the key says:** the LFO's phase advance and its per-chunk slots (a running LFO
writes `loff`/`lpitch`/`lgain` per chunk), the performance pitch's ramp (`pb_step`, the glide across the stretch), the
meters' fall, the bus grouping and its tail loop, the scope's places, the shared LFO's offsets, h1's clocks, and the
split's clears. Those are the parts whose output depends on time, not on a knob.

**Bit-identical, by construction.** A cached value is the same function of the same inputs, so a still stretch renders
what a deriving one did. `dsp_hash` is 0 differ over its 720 existing cases, and a build that ignores the key and
derives every stretch (the "always" ablation) gives the new case's line bit for bit (§4). `dsp-quick`
(`SYNTH_QUICK_CHECK`) passes: 2,720,368 of 3,223,048 chunk parts took the quick path with every one checked.

**The voices' key stays its own, and stays exact.** `cq_gen` is what a held voice compares to decide whether to make
its knobs, coefficients, filter and gains again. It was driven by a 30-byte list (`CQ_P`) read every stretch; now it is
read only in a stretch whose wider key moved, and it bumps only when a byte a voice reads is in that move — a player's
knob, or a mod envelope's time, must not cost the quick path its most common path. `me_prepare` and the LFO's route
line keep bumping it exactly as before, so the quick path's behaviour is unchanged; the tests that pin its arithmetic
(`synth_test`'s "menv early-out" cases) pass untouched. `VK_N` is 36 bytes.

## 2. The split, measured before touching it

The host's instruction model (`LOOM_WORK=2`, k = 0.226 ticks an instruction, read deltas) with throwaway timers in
`synth_prepare` (not committed). Ticks a stretch, one core; an idle project (8 tracks, 724 stretches) and slackwater
(17,181 stretches, 1.05 a block). Each part was timed on its own, so the parts' sum carries a timer inside each of them;
the whole function was timed again with one outer timer on both builds — **2,617 ticks a stretch at `981221cc`, 1,224 on
the branch**, the same reading either way:

| part, a stretch | idle | slackwater | this landing |
|---|---:|---:|---|
| the voice key (`CQ_P`'s 30 scattered reads) | 892 | 902 | read only when the wider key moved |
| `ins_tell` (the two inserts' slot numbers) | 442 | 448 | skipped when unchanged |
| `prepare_bus_gains` (the level, two sends, a cos and a sin) | 371 | 428 | skipped when unchanged |
| the character's four bytes (`bus_ch`) | 263 | 284 | skipped when unchanged |
| `me_prepare` | 299 | 306 | skipped when unchanged |
| the LFO's own values (rate, amount, route, fades) | 167 | 201 | skipped when unchanged |
| **the key it now reads instead** (71 bytes a track, plus the perf's 6 and a lock compare) | — | — | **+456** (57 ticks a track) |
| the LFO's slots (a running LFO) | 192 | 330 | must run |
| the performance pitch's ramp | 213 | 243 | must run |
| h1's clocks | 264 | 265 | must run |
| the meter's fall | 149 | 157 | must run |
| the bus's tail loop and grouping | 179 | 188 | must run |
| the scope, the shared LFO, MOD VIEW's pick, the head, `mod_publish` | 140 | 156 | must run |
| the parts' sum (each with its own timer inside) | 3,578 | 3,895 | |
| **`synth_prepare`, one outer timer** | — | **2,617 → 1,224** | |

Beside it, the rest of the stretch (`render_sub`, same probe): `perf_tick` 173–179, the queue's order and idle
145–256, the kit slots 67–72, the master's group 37–47, the tap 41–50, the zerofs 20–25.

A block is 256 frames, its budget 139,315 ticks at k = 0.226, so **`synth_prepare` is 2.8 points of one core's block**
and the whole derive this landing skips is ~1 point of it. That is what decided the verdict in §3: the programme's
finding 2 ("the per-stretch set-up costs 4–6 points a stretch") is true of the *stage* — its timers, the second core's
hand-off and `perf_tick` — and not of the derivations inside it, which are a quarter of `synth_prepare`.

## 3. What it buys, on the host

`LOOM_WORK=1` (the model's own work count, which the timers do not inflate: deterministic to 0.1 over three runs a
side), baseline `main` at `981221cc` against the branch, the same host binary tree either way:

| host, modelled load % | baseline | the branch |
|---|---:|---:|
| idle (a fresh project, stopped, 724 blocks) | 11.6 | **11.1** |
| slackwater, whole song (16,368 blocks, 91.4 s) | 41.0 | **40.5** |
| slackwater's worst block | 76.4–76.5 | **75.5** |
| slackwater's `prep` share (`LOOM_WORK=2`, which counts the profiler's own reads) | 42.45 (three runs: 42.14, 42.39, 42.82) | **41.44** (41.03, 41.49, 41.79) |

The model reports the load the two cores share, so −0.5 points of load is **−1 point of one core's work**, in both
cases. The voices' and the master's shares did not move (`synth1` 39.6–40.3 either side, `mst` 11.09 in
every run), so no audio-path work was traded for it.

**Against the programme's estimate (slot 3 −3 to −5, idle −2 to −3): a fifth to a quarter of it.** The two cases are the
ones measured; a song with fewer tracks or a lighter LFO would see less, a heavier one more. The reason is §2:
the estimate priced the whole `prep` stage as redundant set-up, and the derivations are only a part of it. Two further
routes were priced and not taken here:

- **The same cache keyed on a generation instead of a byte compare** (`epar`'s writers counted, the way
  the locks already say theirs): it removes the key compare and the voice key too, ~2,200 ticks a stretch instead of ~1,000,
  but a writer that missed its bump would leave a knob dead until something else moved the track. The byte compare
  cannot miss. It is a decision about risk, not about points, and it is not this landing's.
- **The LFO's route past four** (`lfo_ext` -> `menv_target_ok` -> `tp_info_par` every block) is the to-do's own row;
  this landing's key now skips it in every still stretch as a side effect, which that row may want to know.

## 4. RAM and ROM

| | baseline | the branch | delta |
|---|---:|---:|---:|
| image | 583,184 B | 583,872 B | **+688 B** |
| RAM code | 33,304 B | 33,304 B | 0 |
| the pool | 322,808 B | 323,608 B | **+800 B** |
| free SRAM | 31,928 B | 31,128 B | **−800 B** |

The 800 B is state, not code: ~100 B a track — the key (71 B), the voice key (36 B, in place of the 30 B `cq_sig` that
went), two lock generations, the cached LFO values, the shared LFO's destination and the stale flag. About 1 point of a core's work a
kilobyte on the host's own figures; the unit's three-runs-a-side is what decides it under the owner's rule, and it is
not run yet (§6).

## 5. The case that pins it

`dsp_hash`'s **"set-up moved"** (721 cases now, 0 differ): a held chord whose track's knobs, character, pan, level,
sends, LFO, Insert 2, mod envelope, the performance's offsets and the tempo sit still across twenty-five stretches and
then move, one at a time, three stretches apart, with the block hashed after each. Each term of the key was blinded in
turn and the case's line moved every time — the four ranges, the performance's bytes, the lock generation, the tempo,
the LFO's knobs and the voice key:

| blinded | the case's hash |
|---|---|
| nothing (the reference) | `d4fc74b43385cffd` |
| range A / B / C / D not compared | `01568640…` / `09d300db…` / `e450fd9b…` / `14c25ee5…` |
| the performance's bytes not compared | `c67698fe…` |
| the lock generation not compared | `687aa64e…` |
| the tempo not compared | `1f099c15…` |
| the LFO's knobs not in the voice key | `8a8e0e0b…` |
| the voice key's list not read | `ee9f323e…` |
| the key ignored, every stretch deriving | **`d4fc74b4…` (the same)** |

The last row is the exactness argument in one line: the derivation's cost is the only thing the cache changes.

**The review's blocking finding: a kind change in flight.** `engine_set_all` publishes the project's bytes into `ppar`
(the array the synth reads) and *then* queues `C_ALL` (the copy the kit path reads, `epar`); an interrupt landing
between the two renders a stretch where `synth_prepare` derives the new kind's slots and `render_sub`'s kit loop then
tells them the old kit's again. The stretch after the load's `C_ALL` sees no byte changed, so the cache believed its
derive was current and the slots stayed the kit's — for ever: a MIDI track kept a synth's plate and its pool blocks, a
synth's plate stayed off behind a kit with no unit. Before this landing `ins_tell` ran every stretch and repaired it in
one; the cache removed the repair. `engine.c` now says so when the two engine bytes disagree (`synth_slots_kit`, one
compare a kit track a stretch, nothing in the steady state) and the next derive runs. `tests/host/engine_slot_test.c`
gained the interleaving — a kit whose project bytes become a pm track with a delay, a render in the gap, then the
`C_ALL` — and it fails without the fix and passes with it. The test's own comment notes why `project_apply`'s host hook
cannot reach the window: it is inside `engine_set_all`, between its publish and its command.

**Another gap the new case found, and this landing fixes.** Changing the LFO's *type* under a held note did not tell its voices:
`cq_gen`'s LFO-route line only sees a route past the module's four, so a wave's offset on the filter could sit on a
voice that had become a wobble's. `SYNTH_QUICK_CHECK` flags it (`voice 0 … changed on the quick path (parts 7)`, a
cutoff with the old route's offset). Fixed by putting the LFO's six knobs in the voice key (`LK_P`), which is what the
quick path's own rule wants; only the new case's line moved in `dsp_hash`, so no existing sound changed. `synth_lock`
also gained the early-out it needed (a lock naming the value it already holds counts nothing), without which a
repeating p-lock would have re-derived its track every step.

## 6. The unit run

Unit 1, the store backed up first (`build/backups/20261209T064130.185787Z`), Bluetooth audio streaming throughout (the
`bta` share 7.7 either side), the same projects, the same sequence of runs on both sides, `main` at `981221cc`
(build `040CE1F0`) against the branch (`43B9A73E`). Three runs a condition, 60 s of audio each by
`tools/load_probe.py --song` (slots 3, 4 and 8) and `tools/perf_read.py --every 5 --for 30` for idle; the run-to-run
spread within a side was ≤ 0.02 points on `all` and ≤ 0.05 on `prep`.

| | | `main` `040CE1F0` | landing `43B9A73E` | delta |
|---|---|---:|---:|---:|
| idle (18 windows) | `all` | 24.06 | **22.86** | **−1.20** |
| | `prep` | 7.11 | **6.06** | **−1.05** |
| slot 3 (the owner's song, 12 voices) | `all` | 53.92 | 53.83 | −0.09 |
| | `prep` | 9.48 | **9.13** | **−0.35** |
| | its worst block | 98.2 | **97.8** | −0.4 |
| slot 4 (16 voices) | `all` | 71.82 | 71.89 | +0.07 |
| | `prep` | 9.62 | **8.60** | **−1.02** |
| | its worst block | 118.5 | **117.4** | −1.1 |
| slot 8 (5 voices) | `all` | 46.61 | **46.31** | **−0.30** |
| | `prep` | 9.11 | **8.03** | **−1.08** |
| | its worst block | 75.4 | **74.0** | −1.4 |

No guard trip and no dropout in any of the 24 runs; the voice counts are the baseline's (12, 16 and 5).

**What it says.** `prep` falls in all four cases — the landing's own claim, on the unit — and the slowest block improves
in each song. `aud all` falls where the block's limit is the first core (idle −1.20, slot 8 −0.30); on slots 3 and 4 it
is flat (−0.09, +0.07) because there the other core or the wait sets the block: core 0's saving arrives as `wait` and
as a different split of the queue's items (`synth0` +0.22, `synth1` −0.36 on slot 3), and core 1's effects job reads
0.5 to 0.6 higher on the songs and 0.3 lower at idle. The programme's rule that layout alone moves things is part of
this: the image grew 688 B. The four `prep` figures, the four `all` figures at idle and slot 8, and the three worst
blocks moving the same way are what the landing is kept on.

**Why slot 3's `prep` gain is the smallest of the three.** The bus part of the cache is made again when a track's bus
starts or stops (its level's glide snaps at a start, so `synth_prepare` watched for it) — and slot 3's arrangement has
tracks entering and leaving constantly, while slot 4's sixteen voices hold its buses on and slot 8 has few. Measured on
the host as a count, not guessed: on slackwater the key moved 32 times in 137,448 track-stretches but the bus's derive
ran 383 times, 352 of them bus start/stop. Its own landing: the snap is one store (`bus_lev_cur = bus_lev`) and can run
outside the derive, which would leave `busmv` = the key plus the two LFO terms.

## 7. Not this landing

- The bus start/stop re-derive above (§6's last paragraph): done since, §8.
- The programme's other landings (A, C, D) and its doc, which lives on `perf-shared-path` only; `SYNC.md`'s citation of
  `68-shared-path-programme.md` dangles on `main` and needs the programme doc landed (as 76 or later) or that line
  repointed.
- The one-core idle comparison, parked by the owner.
- Rendering without stretches, which would remove the costs this landing only shrinks, and is a sound change.

## 8. A lock's own parts, and a bus's start

Two follow-ups, both bit-identical, aimed at the blocks where notes start and where a MOD lane glides:

- **A bus's start is one store.** The level's snap (`bus_lev_cur = bus_lev`) runs outside the derive, so a track that
  comes in or goes no longer makes its gains and its two inserts again.
- **A lock makes again only what reads it.** The derive is four parts: the held voices' key and the engine's knobs
  (`track_voice`), the LFO's and the mod envelopes' numbers (`track_mod`), the bus's gains (`prepare_bus_gains`), the two
  inserts (`track_ins`). `lock_parts` names the parts each parameter reaches; one it does not name moves all four. A MOD
  lane's glide is one lock each time its rounded value moves. The tempo (the LFO's rate), the performance's offsets (a
  throw's cut, pan and sends, mute), the level and the pan name their parts as a lock does (`trk_key`); any other knob of
  the project's moves all.
- **The held voices' key leaves out what no voice reads**: the level, the two sends, and the track LFO's speed and amount
  (they move the offset, and a part that adds an offset never stands). A lane on a send no longer makes every held voice
  of its track set up again (`cq_gen`).
- **The voices' plan makes only the moved numbers** (`voice_plan`): each envelope number, the resonance's, the low cut's
  and the pan's gains from their own byte's bit of the key.
- **The shared LFO names one part too** (`glfo_bus`): the inserts when it rides the character's amount, else the gains;
  the destination it leaves is named with the one it takes.

**The check.** A `SYNTH_QUICK_CHECK` build makes every part left standing anyway and aborts when a plan, a control or a
slot moves (`derive_check`). `dsp_hash`'s `set-up locked` cases lock and let go every parameter on every engine: taking
any part away from a parameter that names fewer than all fails that check, for all of them. `set-up shared lfo` turns the
shared LFO between the inserts and the gains while locks move the other part.

**Estimated, not measured on a unit** (the instructions and flash lines a block runs, 1.6 cycles an instruction and 500 a
line, over 220 blocks a song): `synth_prepare` in a block with four notes or more, first stretch and second, in points of
a block.

| Song | First stretch | Second stretch |
|---|---:|---:|
| Overdrive | 1.81 to 1.23 | 2.39 to 1.16 |
| Redline | 0.98 to 0.82 | 1.71 to 0.83 |
| Bastion | 0.56 to 0.48 | 1.94 to 0.60 |
| Oddwire | 2.50 to 1.63 | 3.04 to 1.90 |

**On the unit** (`E96C7BF4`, with the rest of its round; one run a build): the stage's mean did not move in Halation, Overdrive, Redline
or Bastion. In the slowest block it fell in three of them (10.5 to 7.7, 12.2 to 9.9, 7.1 to 5.6) and rose in Overdrive's (9.1 to 11.8),
which is another block now. Kept for its shape ([96](96-loop-splits.md)).
