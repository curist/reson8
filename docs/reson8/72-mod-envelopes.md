<!-- SPDX-License-Identifier: MPL-2.0 -->
# 72 — Landing 6b: the mod envelopes

**Status: done 2026-12-05 on branch `landing-6b-menv` (off `main` `947933a3`, `main` `c38225b9` and `9d179cf0` merged in;
head `e3e914da`, then these records); reviewed (a review a task, the final gate and its fix wave, a re-review); merged
into `main` with these records. Unit 1 runs it.** Design: the
spec; plan: the plan;
the programme's row: [53](53-upstream-capability-programme.md); the port's record: [SYNC](../upstream/SYNC.md) "Landing 6b".
The unit's runs and installs are in the workspace memo (`../../../FM1-HISTORY.md`, 2026-12-05), not here; the figures
below that come from it say so.

Upstream LOOM's mod envelopes at `c45306c` (`4c43de6`, `c45306c`, `e50c0d0`): two envelopes a synth voice, each with
ATTACK, DECAY, RELEASE and AMOUNT on the knobs and TARGET, SUSTAIN and LOOP on SEL (ENV's "Mod env 1" and "Mod env 2"),
moving one knob of the sound a chunk (64 frames, 1.45 ms) as `me_chunk` steps them. They are lockable, MOD can ramp their
knobs (not TARGET), MOD VIEW draws them, they live in `par[]` and `SETG`, and a user preset keeps its own (`PRME`).
Unlike MOD (71) this is audio-path CPU in `voice_chunk`, so the load decided its shape: a spike (§2), then the landing.

## 1. The baseline (Task 0)

Measured on `main` `947933a3` the day the landing began; the plan's figures were the ones of its draft at `10354113`, and the
sync round of the same day (ld.lld's folding, LOOM v0.24's features) had moved them. Every figure in the plan reads as
this table.

| Figure | plan (`10354113`) | measured (`947933a3`) | why it differs |
|---|---|---|---|
| image | 587,304 B | 584,768 B | −2,536: ld.lld's folding −4,472, v0.24's features |
| free SRAM | 42,280 B | 42,248 B | −32 |
| RAM code | 30,160 B | 30,160 B | — |
| `synth_t` | 20,736 of 20,864 | 20,736 of 20,864 | — |
| `dsp_hash` | 672 | 672 (0 differ) | — |
| CPU1 stack | 2,072 of 2,560 (margin 256) | the same | — |

`make build`, `make test` and `make check` passed there. Later, `main` took `c38225b9` (a project saved before the low
cut loads, §4) and the sliced erase `9d179cf0` (RAM code +1,616 B, free SRAM −1,648 B); the branch merged each, so the
budgets in §6 are against `9d179cf0`.

## 2. The spike: how the voice path was chosen

Upstream's shape costs audio-path CPU, and the owner's rule for the landing (spec §8) took only optimisations that do not
change the sound. So the spike built the branch three ways at `6ed6ad0f` (flags, long gone): **S0** the voice path as
upstream's mechanism; **S1** O1-O3, bit-identical optimisations of it; **S2** O1-O4, O4 keeping a voice's overlay between
chunks (+1,344 B of `synth_t`). `dsp_hash` held 702 cases / 0 differ in all four flag builds, so every pick is the same
sound. The parent was `main` `c38225b9`, the unit's own firmware.

The runs were on unit 1 (`load_probe --song`, 60 s, `aud all`; the figures, the eight slots, the guard and drops are in
`../../../FM1-HISTORY.md` 2026-12-05 "unit 1 measures landing 6b's mod-envelope spike"). The rule: the sum of slots 2, 6, 7
and 8 (the stress and the musical cases); **S1** unless it is higher than S0; **S2** over S1 only at ≥ 0.5 points a KB of
its RAM (70's bar; soft under ~2 KB). Sums: S0 242.28, S1 240.22, S2 238.47. The pick is **S1**. S2 bought 0.44 points a
slot for 1,344 B, **0.33 points a KB**, under the bar and soft, so **O4 is not taken** (a row of [70](70-ram-for-cpu.md)).
The settled runs of S1 repeated: slot 1 59.55 ×3, slot 2 61.70 ×3, whale 61.14-61.15, rubber_squelch 57.08-57.10.
O5 (a cheaper step still) was not built. The landing carries O1-O3 unconditionally, no flag, no S0 shape.

**The idle finding.** With both envelopes off (slot 1) the spike's builds were +0.94 to +1.04 over the parent's harbor,
outside its spread, all in `prep` (10.31 → 12.16-12.44). A code read puts 6b's all-off work at ~0.1 point (`me_prepare`'s
per-block cache compare); the rest is most likely layout and core 1's sync wait inside `prep`. The landing folds in an
**early-out**: `me_prepare` returns at once for an envelope that is off and was off (bit-identical, tested), so a track
with no envelope pays a compare of what it was made from. The landing run measured idle at +0.43 over `main` (`prep`
11.08 against 10.10), the spike's +0.94-1.04 about halved (memo, "unit 1 on landing 6b").

## 3. What shipped

By task (the plan's numbering; each reviewed).

- **The ids, tables and optimisations** (T1-T2). `TP_ME0`..`TP_ME(1, ME_LOOP)` after `TP_HPF` (`synth.h`), `NTP = TP_ME0 +
  14`; `ME_P`, `ME_TARGET` (15 entries, `_Static_assert`ed), `menv_*`; `me_prepare` (the target, its range, its amount in the
  target's units, the four coefficients a chunk; cached on `me_in`), `me_chunk` (steps both, adds a pitch envelope's cents
  to `c->pitch_off`, writes any other target into a local copy of the locks, `lk`).
- **The targets** (T3). `menv_target_ok(par, i)` and `tests/host/menv_walk.c` (`menv_walk_test.sh`, 19 rows): §5.
- **The spike** (T4-T6) and the fold of its pick and the early-out (T7): §2.
- **The store** (T4b, T8). `SETG` at three strides, `PRME`: §5 below and [54](54-store-rules.md).
- **Pages, MOD VIEW, MOD** (T9-T11). ENV's five pages (Envelope, Filter, Filter env, Mod env 1, Mod env 2), `list_menv`,
  `draw_env(2 + e)` with the dot, `mv_menv`, `ktp`'s tick; `mod_target_ok` takes the envelopes' knobs and refuses TARGET.
- **Records and the manual** (T12): SYNC's "Landing 6b", MANUAL, the screenshot.
- **The final gate** (T13): §7.

## 4. The seams, S1-S17, in the code

Every difference from upstream at `c45306c`; the spec's §3 table has each with its reason. Where each sits:

| # | What | Where |
|---|---|---|
| S1 | ids: `TP_ME0` after `TP_HPF`; in `lock2[]` past `TP_I2EF` | `synth.h` (`TP_ME0`, `NTP_LOCK2`); `synth.c` `lock2[]`, `synth_lock` |
| S2 | the target table, 15 entries | `synth.c` `ME_TARGET`, `menv_target_par` |
| S3 | `(par, i)` through `tp_info_par`; start-only targets excluded | `synth.c` `menv_target_ok` (and the walk's amendments, §5) |
| S4 | the overlay's copy, `P`/`pf` as macros on `lk`/`lk2` | `synth.c` `voice_chunk`, `me_chunk` |
| S5 | the quick path takes the long way for a moved envelope's part | `synth.c` `me_part`, `me_mv`; `dsp-quick` |
| S6, S7 | the rate (every chunk) and the count (two) | `synth.c` `me_chunk` |
| S8 | the note events | `synth.c` `voice_start` (from 0), the mono restart (`rt`, from where they are), legato (on), `me_release`, `voice_release` and the steal's fade |
| S9 | `mod_publish` with no cutoff fold; `ktp` takes `mp` for the cutoff | `synth.c` `mod_publish`; `pages.c` `ktp` |
| S10 | MOD refuses TARGET everywhere and every `TP_ME*` on a kit or MIDI track | `pages.c` `mod_target_ok`; FX I/II refuse them too |
| S11 | the store: `par[]` and `SETG` grow, older loads with the envelopes off, user presets in `PRME` | `project.c` `settings_unpack`, `tracks_from`, `presets_save`; `container.h` `CT_PRME` |
| S12 | the host words | `synth.h` `tp_appended_name` |
| S13 | undo: every knob and SEL row through `set_tp` → `undo_sound` | `ui.c` `set_tp` |
| S14 | a sound taking a track; the lock kept between synth engines | `synth.c` `sound_default`, `menv_defaults`; `ui.c` `sound_reset`, `xl_dead` |
| S15 | the stack: CPU1 2,072 of 2,560 B, margin kept | `base/tools/stack_depth.py`; `voice_chunk` |
| S16 | the fourteen travel with a sound | `ui.c` `par_sound`, paste sound; `dump.c` `dump_in_sound`, `dump_preset_par` |
| S17 | a pulse voice's cost priced at the envelopes' reach | `synth.c` `pulse_cost_of`; test hook `synth_host_pulse_cost` |

**Beyond S1-S17** (the ledger's "not S1-S17" lines; each is in SYNC's port section): the cache key of `me_prepare` adds E1,
E2 and X1 (their ranges move with the engine); `me_prepare`'s `cq_gen` bump only on a change of the target, amount or range;
`ENV_*` in `synth.h` and the host accessors; an `own == 0` tail skips `me_chunk`; a converted v1 store gets the envelopes' defaults
through `tracks_v1`'s `menv_defaults`, not zeros (an amount of -100 %); A_ME_* after A_TEMPO; the manual's "SUSTAIN" for upstream's stale
"RELEASE" (`c45306c`'s slip); the Envelope card's second line; no Acid/Osc2/Mod pages.

## 5. The store, and the walk

`SETG` is read at three strides (this build's, `main`'s before 6b, and the one before the low cut, `NTP_V2LC`): the two
older load with both envelopes at their defaults (off), the second also with the low cut off; any other length is refused
with no slot. `PRME` (224 B = 16 presets × 14) is the presets object's fifth section, written by every save, absent =
every user preset's envelopes off. The presets object is 3,692 of 3,840 B (20 + 4×16 + 848 + 2,520 + 16 + 224). The rule
itself is the fifth case in [54](54-store-rules.md).

**The walk** (`tests/host/menv_walk.c`) went through every engine and mode for each of upstream's 15 targets. Three
amendments of the spec's §7 table, each a refusal under S3's own rule (a target nothing reads once a chunk): hybrid X4
refused always; hybrid X2 refused on keyed sets (piano, guitar, bass) and live on held sets; lofi X1 refused on STEP. The
MOD walk (`mod_targets_test.py`) found 526 targets, 0 failed.

## 6. The owner's decisions

- **A project saved before 6b loads with the envelopes off** (2026-12-05), at its own stride, and saves at this build's.
  This reversed the spec's §4.1 decision 3 (refuse); it came with `main`'s `c38225b9`, which let a project saved before the
  low cut load with the low cut off, and the owner chose the same for the pre-6b stride and the pre-low-cut one (Task 4b).
- **The rate and the count stay upstream's** (two, every chunk): only optimisations that do not change the sound.
- **The spike's flags go**: the landing has O1-O3 unconditionally and no S0 shape, no flag.
- **Keep 6b on unit 1** ("whatever makes the job easier; what we care about is the build `main` ships"). A project saved
  now writes the longer track: a build before 6b refuses it as OLD FORMAT and never writes over it.
- **`main` merged into the branch after Task 7** (the sliced erase), not a rebase: cited SHAs and the existing merge stay.

## 7. The review

A review a task, each against the spec: T1 clean; T2 approved with six minors (three joined a fix round: the
`dsp_hash` cases for a steady-level amount or target change and the gains rows, `me_prepare`'s `cq_gen` bump narrowed to a
real change, the steal fade's release); T3 clean; T4 conditional on S0's `me_chunk` shape (+120 B unexplained), restored and
mutation-checked; T4b, T5 and T7 clean; T8 clean; T9 one important (the `menv.xy` undo lacked a dump equality, fixed with a
host-only caption readout, `envcap`); T10 clean; T11 one fix round (`modcut` against the voice's own cutoff, the dot moving;
a host-only `modcutdiff`); T12 clean.

**The final gate** (range `9d179cf0..12109ada`): ready after fixes, 0 critical, 0 important. F1 `me_in`'s 0xFF is
load-bearing, not belt-and-braces (a test probes it, mutation-checked); F2 SYNC said the steal fade has no release, wrong
(`me_release`); F3 `me_mv`'s dead bits 2-3; F4 two stale test comments; F5 a comment that `tp_info_par`'s rings are used
from the audio thread; F6 nits; and SYNC's small gaps (host hooks, `tp_text_par` "-", the `INS_P` resize, `par_now`'s
clamp). One fix wave (`e3e914da`), the re-review found all addressed. `me_prepare`'s size trim was not taken in it (§9).

## 8. The budgets, against the spec

Against `main` `9d179cf0` (586,212 B, RAM code 31,776 B, free SRAM 40,600 B); the branch's clean build at `12109ada`
(`935DA771`), the fix wave moving the image by −8 B (`e3e914da`, 592,516 B).

| Budget | spec | built |
|---|---|---|
| image | +3-5 KB | **+6,312 B** (592,524 at `12109ada`): the synth ~3.9 KB (`me_prepare` ~1.6 KB inlined into `synth_prepare`, `me_chunk`, the tables and names), the pages and presets ~2 KB (ENV's pages, `list_menv`, `draw_env`, the host's and the dump's words, `PRME`) |
| RAM code | 0 (nothing placed) | **0** (31,776 B before and after) |
| free SRAM | ~−1.5 KB; ≥ 40,500 | **−1,952 B** (40,600 → 38,648); the spec's floor predates the sliced erase's −1,648; `synth_t` is +960 B of it (21,696 of `SYNTH_BYTES` 21,824); the rest is the 14 ids' bytes in the tracks, the presets' `PRME` and the undo history (`UH_BYTES` 5,076) and the pages' state (the final gate itemised it; the split is in its report, not kept here) |
| `synth_t` | within 128 B | 21,696 of 21,824 |
| CPU1 stack | margin 256 B | 2,072 of 2,560 B (unchanged) |
| presets object | — | 3,692 of 3,840 B |
| `dsp_hash` | 672 bit-identical | **702 = 672 + 30**, 0 differ (24 new on the envelopes' targets, 4 added by the review of T2, `menv slow`, `menv locks beside`) |

**Flash spare**: the app slot is `0x97000`'s, 597,948 B ([53](53-upstream-capability-programme.md), the landing before the
sync); the image is 592,516 B, so about **5.4 KB** is left (5,432 B).
The spike's parent (`c38225b9`) was 584,848 B. The 8 KB spare of 70 is SRAM (free SRAM above the 8,192 B kept), unaffected.

## 9. The unit

On unit 1 at 320 MHz, `load_probe --song`, 60 s a run; the figures are the workspace memo's (`../../../FM1-HISTORY.md`,
2026-12-05, "unit 1 on landing 6b, the mod envelopes"), the bar the owner's (spec §11.1: no under-runs with the stress
pattern, idle within the parent's spread, or explained).

- **The parent** (`F832CDB0`, `main` `9d179cf0`): harbor 58.41-58.42 ×3, `prep` 10.10.
- **Idle** (harbor, both envelopes off): 58.84-58.85 ×3, `prep` 11.08, **+0.43** over `main`.
- **The stress** (a spike's slots): harbor 61.53-61.56, whale 60.90 ×3, rubber_squelch 56.66-56.68, each 0.15-0.42 under
  the spike's settled S1.
- Guard 0, drops 0, no crash in all 15 runs; slowest blocks 87-112 %. The log: every erase sliced (`erase sl` 0 → 67 →
  102), the rails healthy. Not soaked. Build `287C4219`, package `reson8/build/restore/landing6b-287C4219.fwsc`; the way
  back `reson8/build/restore/erase-sliced-F832CDB0.fwsc`.

## 10. Follow-ups

- **`me_prepare`'s size**: ~1.6 KB of control-rate code inlined into `synth_prepare`; a bit-identical `noinline` or `-Os`
  could save ~1 KB of flash. Not taken in the fix wave. **Done** by `bf69ffb7` (2026-12-06): a static helper only cold
  code calls is built `minsize optsize noinline`, so `me_prepare` is its own 862 B function in flash, in every build
  since (unit 1's `FCE51A8E` among them; [the to-do](TODO.md), 2026-12-09).
- **The restore's keybed flicker** on `song_to_unit`'s restore path (the keybed flickered on SEL B's restore, not on the
  end restore of the whole store): the journal erase is still one window (`rs_rec_erase` → `ota_erase`), but the end restore
  went through it without flicker, so the cause is more likely the pool-full path (`rs_late`/`rs_rewrite`) between
  fetches. Not explained; its own change on `main`.
- **The Setup page names knobs the envelope refuses**: lofi STEP's X1 "crush", keyed hybrid's X2 (display only).
- Minors left open, each small: the walk checks refused targets at the default knob and context only and for envelope
  slot 0; no test for a short or long `PRME` or a MIDI-engine lock drop; `store_migrate_test`'s older-case docstring;
  `draw_env`'s comment says "+50 %" (upstream's "+32"); MANUAL's "a scan on every note".

## 11. Verification at the head

`make test`, `make check` and `make lint` pass at `e3e914da`; the host builds, `dsp_hash` 702/0/0, the walk's 19 rows and
the MOD targets' 526 pass; the unit run above.
