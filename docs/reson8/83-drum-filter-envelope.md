<!-- SPDX-License-Identifier: MPL-2.0 -->
# 83 · The drum filter envelope

2026-12-16 · in `main` (`01087bc7`, the merge of `drum-fenv`; build `C0832266`) · landing 2 of
[81](81-loom-v037-programme.md) · Design ·
Plan ·
[Source and adaptations](../upstream/SYNC.md#3e210782-the-drum-filter-envelope-landing-2-of-81-2026-12-16)

**Each of a kit's eleven drums has a filter envelope of its own**, upstream LOOM's `3e210782`: an attack and a decay
beside the filter's reach (`DP_FENV`). A long sound can now open with a short filter zap, where before the zap meant
shortening the sound. At decay 127 ("as amp") and attack 0, the filter follows the amp envelope exactly as it did, so
every kit that does not use it sounds the same: `dsp_hash` reports 0 differ on the 768 existing cases. The Kit env page
(lag, attack, random, length for the whole kit) gives up its place to the per-drum **Filter env** page, and a kit's CC 73
and 72 now set nothing. The 22 new bytes cost 928 B of SRAM and 1,500 B of flash. On unit 1 the build is about 0.7 to 1.1
points of `aud all` under the branch point's on the songs, by the `master` stage, which this landing does not touch;
the envelope itself costs 0.08 points of `aud all` across eleven drums all filtered.

## What landed

- **The parameters** (`app/synth.h`). `TP_DFE0 = TP_ME0 + 14` (344) and `NTP = TP_DFE0 + 22` (366, under the queue's
  511). Per drum, in this order: `TP_DFE(s, DFE_A)` the attack and `TP_DFE(s, DFE_D)` the decay, so `d1.fattack` is id
  344, `d2.fdecay` 349 and `d11.fdecay` 365. `dfe_defaults` writes attack 0 and decay 127 and `sound_default` calls it.
  The attack prints as a time, the decay as a time or "as amp" at 127.
- **Not lockable through the synth's tables**, as upstream: `NTP_LOCK2` stays 25, so `lock2[]`, `mlk[]` and the copy
  loops do not grow, and `DK_D1` ends at `TP_DFE0 - 1`. A kit's lock goes through `lock_on` and `epar`, which cover
  every id below `NTP`. `NTP_ME` (14) names the mod envelopes' count where the code had `NTP - TP_ME0`: left as it was,
  `user_menv` would have grown 352 B and `PRME` would no longer fit the presets object.
- **The DSP** (`app/dsp/drumline.c`, `key_post`). `3e210782`'s float voice form: `featt`, `fedec`, `feg`, 12 B a
  voice after `eg`. `dvoice_t` goes from 256 to 268 B (a static assert pins it) and `drumline_t` from 2,128 to 2,224 B on
  the device, inside `DRUMLINE_BYTES` 2,240; the kits live in `dl_mem`, outside the SRAM budget. `start` converts the
  two values at the hit, from `epar`, so a lock or a lane is heard at the next hit. Per 32-sample sub-block, inside the
  existing `if (filt)`, `own = featt > 0 || fedec < 0`: with `own` false the cutoff term is today's
  `0.5 * (e0 + e1)`, the same expression, which is why defaults are bit-identical; with it true, `key_fenv` (upstream's)
  and `feg` give it. `feg` is stored only under `own`. Upstream has no `own`: it always uses `0.5 * (feg + f1)`, which
  equals `e` while the filter stays on but not after a filter turned on mid-sound.
- **The store** (`app/project.c`, `app/app.h`). No version bump and no converter, under [54](54-store-rules.md)'s
  standing exception.
  - *The project (SETG)*: the 22 ids pack with the track, as the mod envelopes did, as `7c`/`6b` with four strides
    read now (this build's, `TP_DFE0`, `TP_ME0`, `NTP_V2LC`). A project saved at `TP_DFE0` loads with every drum "as
    amp"; `tracks_from` calls `dfe_defaults` every time and `menv_defaults` only when `ntp <= TP_ME0`, since the old call
    wiped a loaded project's mod envelopes at the new stride. Any other length is refused with no slot, and so is a
    longer one: `settings_unpack` now requires the current stride's stream to be used up (the final review's find: a
    later build's longer stride whose stream a token ended in where ours does loaded as a prefix, every track shifted).
  - *The user kits (KITS)* keep their 315 B element and their eight slots: the presets object is 3,692 of 3,840 B, and
    both of upstream's ways to grow it (3,868 B, or 3,884 B with a section) overflow it. A drum's two values go in
    the top bits of its own bytes, **only in bytes the parent build cannot turn into a louder or brighter key**:

    | Bit 7 of | Carries |
    |---|---|
    | `DP_MODEL` | the flag: attack ≠ 0 or decay ≠ 127 |
    | `DP_K1`..`DP_K4`, knobs 5, 6, 7 | attack, bits 0..6 |
    | knob 8, `DP_RANDOM`, `DP_MODE`, `DP_ATTACK`, `DP_HOLD`, `DP_LAG`, `DP_FTYPE` | `127 − decay`, bits 0..6 |

    The reason for the choice: no bit goes in `DP_VOLUME`, `DP_PAN`, `DP_DECAY`, `DP_CUT`, `DP_RES`, `DP_FENV`,
    `DP_DRIVE` or the sends (the nine bytes of `KIT_LOUD`, which a static assert keeps out of the table). A parent
    build that reads such a kit sees a model byte above its table, which its `kit_apply` turns into the kick; the
    bits left in the other bytes make a longer time or another play mode, never a louder or brighter key. A kit saved
    before this landing has zeros there and loads as attack 0, decay "as amp". A drum at its defaults writes every
    bit 0. `kit_load` uses the flag as a gate and masks every key and knob byte to seven bits; `kit_save` masks before it
    ORs the carriers in. `KIT_IMG` is the 315 stored bytes then the 22 values, so `kit_pack` and `kit_apply` stay
    upstream's two `memcpy`s. A host check holds every `DRUMP`/`DRUMX_P` range and every model's eight knobs at 127 or
    under.
  - `project_band_apply` also copies the 22 bytes into T1, for parity with KIT. It changes nothing today (every
    factory kit holds the defaults) and has no test of its own.
  - *Going back*: this build's store is not the parent's (a longer SETG stride, and kit bytes the parent misreads).
    The parent (`61b47d60`) does not check that the stream is used up, so it refuses this build's projects only when
    no token ends at its stride. The way back is the older package and the backup taken before this build.
- **The pages** (`app/pages.c`, `app/ui.c`, `app/midicc.c`). A kit's ENV pages read Amp env, Filter, Filter env, Kit
  filter; the synth's first ENV page is Amp env as well. Filter env is the selected drum's: attack, decay, the reach
  (`DP_FENV`) and one empty knob; the black keys pick the drum. `draw_key_fenv` draws where the envelope takes the
  cutoff, and the Filter page's caption reads "env shifts it", "its envelope opens it" or "closes it" (its redraw hash
  takes the four values `fenv_moves` reads). `act_paste_key` copies the 22 bytes with the drum. A kit's CC 73 and 72
  are `CC_NONE`. The Kit env's four values (`TP_A..TP_R` on a kit) still play as saved, are refused as MOD targets
  (`mod_target_ok`) and reach no page. The manual, [55](55-pages-and-ui.md)'s ENV row and four screens
  (`drum_envelope`, `drum_key_envelope`, `drum_key_filter`, `envelope`) are updated; 25 other regenerated screens differed
  in small regions unrelated to this landing and were not committed.
- **Names** (`app/host.c`, `app/dump.c`). `dK.fattack` and `dK.fdecay` (K = 1..11) in the host's names, `param`, the
  kit knobs and the dump; the fixtures gained the 22 lines for each frozen store and nothing else.
- **The four lint rules** (`tools/lint_param_ranges.py`, in `make lint`; each rule's waiver is
  `param-range: own -- why` on its line or the one before). Each stands for a miss this landing made or nearly made:
  1. `NTP - TP_ME0`, or a range from `TP_ME0` to `NTP` (in C and in the host tests' Python): it counted a DFE id as a
     mod envelope.
  2. An open `>= TP_ME0`, or its reversed spelling (`TP_ME0 <= p`, `TP_HPF < p`), with no `< TP_DFE0` in the same
     expression. The reversed form was missed at first and added in the final review's fixes.
  3. `tp_is_dkey(…) || tp_is_dknob2(…)`: a kit key's id is `tp_dkey(p) >= 0`, which widened to the DFE ids.
  4. A whole-table copy of `DL_DEFAULT_KIT` into a par (both indices variables) in a function that calls none of
     `dfe_defaults`, `sound_default` or `kit_default`: a kit built from zeros has decay 0, a 1 ms envelope, and moves
     every filtered `dsp_hash` case.

  On the parent the lint listed 33 findings (the sites the plan's tasks then fixed); the tree is clean.

## Budgets

The stop figures were taken against the branch point's, not the plan's round-trip ones.

| Checkpoint | Build | Image (free of 630,716) | Free SRAM (2,048 kept) | Main stack | Interrupt stack | CPU1's stack | Host tests |
|---|---|---:|---:|---:|---:|---:|---:|
| P, the branch point (`main` `61b47d60`) | `89BF9EA2` | 611,340 (19,376) | 12,960 | 8,144 | 4,976 | 2,028 | 375 |
| Task 1, the parameters (`91cdd218`) | | 611,532 | 12,032 | 8,168 | 4,976 | 2,028 | |
| Task 3, the DSP (`2ef66d85`) | `14F40ACE` | 611,716 | 12,032 | 8,168 | 4,976 | 2,028 | |
| Task 5, the store (`5d85c303`) | | 612,168 | 12,032 | 8,168 | 4,976 | 2,028 | |
| Task 6, the pages (`ec41f6ce`) and Task 8's tip (`b80c3f09`) | `29A3921C` | 612,828 | 12,032 | 8,168 | 4,976 | 2,028 | 376 |
| **C, the final review's fixes (`afd5302e`)** | **`C0832266`** | **612,840 (17,876)** | **12,032** | **8,168** | **4,976** | **2,028** | **376** |

C against P: image +1,500 B, free SRAM −928 B (the stop was a fall over 950 B: 22 B of headroom), main stack +24 B
(the worst path is now `ota_wire_send > fm1_wdt_feed > fm1_p33_or > fm1__p33_op`), RAM code 40,356 B unchanged, and the
interrupt and CPU1 stacks unchanged on the same paths (`plat_unlock > … > bti_clkn > loom_text`; `… do_lush`). The
928 B are the `NTP`-sized arrays: 22 B a track in `proj.trk`, `proj_par`, `epar` (pool), 26 B in `lock_on`, 22 B in
`pages.c`'s `now[NTP]`; the design put the figure to the owner, who took it with upstream's `par[]` layout (2026-12-16).
The design had estimated 906 B. The presets object stays at 3,692 B (`presets_fit`). Host counts show the shape
of the change, never the unit's load.

## dsp_hash

768 → 778 cases: **0 differ or are gone, 10 new**, checked at Task 1 (the parameters alone, 768 cases, 0 differ), after
the DSP and before the new cases (768, 0 differ), and at the tip. The ten are `drum fenv {lp,hp,bp} {decay,attack,both}`
(decay 50, attack 60, both 30 and 70) and `drum fenv amp off` (LP, filter decay 70, amp decay 127: the filter's own
envelope under an amp that does not end). `dsp-quick` is the same 778 with its quick checks. The reference diff against
`61b47d60` is 10 insertions and no deletion.

## Tests, failing first

| Check | Before the change | After |
|---|---|---|
| `drumline_test`: its own decay | darker by itself 0.993 → 0.958, FAIL | 0.436 → 0.121 |
| its attack opens over the hit | 0.993 → 0.969 FAIL | 0.158 → 0.969 |
| a decay turned mid-sound is heard at the next hit, and a hit on the key again takes it | FAIL on the second half | ok |
| `store_migrate_test` `dfe_case`: a project at the parent's stride loads, every drum as amp | refused, slot 8 | loads, values kept |
| `sections_test` `kit_fenv_case`: a kit saved with envelopes round-trips, and one with no top bit set (the parent's) loads over d2 50/20 and d9 127/0 as amp | (a) failed: d2's and d9's values read 127/0, 0/127 | ok |
| `dfe_case` 4: a stride 22 ids longer (`setglen 388`) is refused, no slot, objects unchanged | loaded, `projslot 3` | refused |
| `drumfenv.xy` (pages, `spin K2 -50`, save, reboot, SAVE KIT, KIT, COPY and PASTE SOUND, undo, a held step's lock) | 18 FAILs | rc 0, 30 ok lines |
| `midicc.xy`: a kit's CC 73 and 72 | `par1.10` 19, `par1.12` 20 | 0 and 64 |
| `mod_targets`: every DFE id taken on a kit, on page 10 | 44 failed | 544 targets taken, 0 failed |
| `lint_param_ranges` on the parent | 33 findings | clean |

The `drumline_test` second check compares a re-hit at decay 100 with the same re-hit at 40, not with the first render:
the first comparison would pass without the DSP, because the restart alone differs. `BIG` in `sections_test` is 2,747,
from bisection against the object the case actually saves after load and a preset save (1,035 B), where the plan's
formula over the first-saved object (1,021 B) gave 2,761 and failed; it keeps 2 B.

`make test` 376 (375 at the parent), `make check` clean. The final review (opus, Tasks 1–8) found 0 critical and 0
important and 7 items, all fixed in `d8922a55`..`afd5302e` and re-reviewed with no new finding: `kit_fenv_case` (b)
could not fail (T1 was already 0/127 when the parent's kit loaded: it now sets d2 and d9 first), lint rule 2's reversed
form, the exhaustion check of the SETG stride (with `dfe_case` 4 and the host's `setglen` widened to `NTP + 1 ..
NTP + 22`), `draw_key_filter`'s hash, a stale `kit_load` comment, one manual sentence and the design's "going back".

## The unit

Unit 1 (F508) at 320 MHz, `load_probe --song` for 60 s a song, **one run per build**, with Bluetooth audio streaming
to an Audioengine A2+ throughout. Every run reported no crash, `clock boot sys 02`, rails `0B 1B now 0B 1B x0`, and no
heals or fq trips. P is `89BF9EA2`, `main` at `61b47d60`, which the unit already ran. C is `C0832266`. `ring … under` is
a since-boot counter, so each figure is its after-minus-before; the drops equal it in every run.

Slots 1, 4–8 are harbor and the owner's five songs (long_exp, shallows, tirta, rainysunday, waterdrum). The kit's
stress pair is harbor with every drum of T1's kit filtered (filter type 1, cutoff 70, resonance 40, reach `fenv` 100;
`tools/demos/fenv_load.py score`): **A** (`harborfamp`, slot 2) with the envelope as amp, **B** (`harborfown`, slot 3,
C only, since P cannot take `d1.fattack`) with attack 10 and decay 45 on every drum.

| `aud all` mean (worst) · `drum` · guard · drops | P `89BF9EA2` | C `C0832266` | C − P |
|---|---|---|---:|
| harbor (1) | 58.56 (101.5) · 1.01 · 0 · 0 | 57.86 (101.3) · 1.06 · 0 · 0 | −0.70 |
| harbor, every drum filtered, as amp (A, 2) | 59.22 (104.3) · 1.05 · 0 · 0 | 58.45 (103.6) · 1.10 · 0 · 0 | −0.77 |
| harbor, every drum with its own (B, 3) | not takeable | 58.53 (103.1) · 1.11 · 0 · 0 | |
| long_exp (4) | 75.01 (115.5) · 1.08 · 0 · 0 | 74.22 (115.8) · 1.12 · 0 · 0 | −0.79 |
| shallows (5) | 57.81 (94.8) · 0.83 · 0 · 0 | 56.72 (93.9) · 0.87 · 0 · 0 | −1.09 |
| tirta (6) | 52.52 (77.0) · 0.17 · 0 · 0 | 51.43 (76.3) · 0.16 · 0 · 0 | −1.09 |
| rainysunday (7) | 84.25 (120.5) · 0.74 · **5** · **1** | 84.06 (118.2) · 0.76 · **5** · **2** | −0.19 |
| waterdrum (8) | 69.02 (105.1) · 1.64 · 0 · 0 | 69.21 (105.6) · 1.69 · 0 · 0 | +0.19 |

`ring … under` rose by the drops on rainysunday (P 1, C 2) and was 0 on every other run. **B − A on C is +0.08
points of `aud all`** (`drum` 1.10 → 1.11): giving all eleven filtered drums an envelope of their own costs nothing
this run's resolution can see. Only a sounding voice with its filter on and an envelope of its own pays (one division
in the attack, one `fm_expf` after it). The filtered harbor (A) is over plain harbor by +0.6 on P and C alike,
the filter's own cost and not the envelope's.

C is under P on harbor, long_exp, shallows and tirta by 0.7 to 1.1. The difference sits in `master` (−0.9 on each:
5.95 → 5.02 on harbor, 8.22 → 7.30 on shallows), code this landing does not touch, so it is layout and the landing
claims no gain. It was not repeated: one run per build. Rainysunday trips its guard on P
too (5 here; 4–10 in 82's four runs), and trips it 5 times on C: **its 2 drops against P's 1 were accepted by the
owner** (2026-12-16), the guard counts being the same. The load of an envelope on a kit that sounds long stays unmeasured
past this stress pair: harbor and the owner's songs do not use the filter's own envelope, and the drum stage is about
1 % of them (81's `key_post` trial).

## Decisions

- **`3e210782`'s float voice form** over `12fb38fb`'s 4-byte one: the 12 B fit the kits' fixed
  reservation, so the 4-byte form's saving buys nothing here, and the float form costs less per sub-block. No
  float-vs-4-byte round on the unit.
- **Upstream's `par[]` layout, +928 B of SRAM**, over a kit-only side array (about 0.5 KB less,
  but a second path at every seam that speaks a `par[]` index: the hand port SYNC's rule forbids) and the kit's
  synth-only ids (one byte, two meanings by engine).
- **The kit store in the bytes' top bits**, over seven user kits plus a section (one kit slot lost), kits without the
  envelope (SAVE KIT would drop it) and a second presets object (a flash-map change). It costs no bytes and no slot.
- **No skip of `key_fenv` at reach 64**: it saves only for an envelope that moves nothing, and a stale flag is needed
  to keep `feg` right when the reach turns.
- **Rainysunday 2 drops against 1 accepted**.
- **Subagents stood in for pi and GPT Astra** in this landing (the session offered only Claude agents): implementers on
  Sonnet, the Task 5 store on Opus, reviewers on Opus.

## Not done, and why

- **The parent's refusal of this build's SETG stride has no direct test.** `old_reader_test` pins two older builds,
  and its reader refuses on PATT before it reaches SETG. A direct test pins `61b47d60` as a third old build; not built.
- **`draw_key_fenv`'s tint-and-pen loop duplicates `draw_key_env`'s**, by the plan; an `env_paint` helper later.
- **Minors left**: `songkit_test` does not exercise `d1.fattack`; a filter turned on mid-sound with an envelope of its
  own reads a stale `feg` for one sub-block (upstream's, documented); a loop restart reads the values again.
- **The GLO-held hunks** (`f363ceec`), `12fb38fb`'s 4-byte voice, `presets_image`, `format38.*`, the web presets and
  acid's page name: [SYNC](../upstream/SYNC.md#3e210782-the-drum-filter-envelope-landing-2-of-81-2026-12-16).
- **Idle and a repeat run**: not run. The landing is bit-identical at defaults and its added cost is on voices that use it.
