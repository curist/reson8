<!-- SPDX-License-Identifier: MPL-2.0 -->
# Upstream sync tracking

The standing record of what each upstream has been **compared to**, what was compared, and what was taken or
left. [The source manifest](source-manifest.json) and the `reference/*-2026-11-15` tags are the 2026-11-15
import snapshot and do not move; this page does. What is taken is the next section's rule, inside `AGENTS.md`'s
(Reduction, Platform, Hardware); [the provenance notes](README.md) say how a port is recorded.

[H1 chord presets](h1-chords.md) (2026-12-19) maps ten Tartan references at Loom `81f24644`
to H1 sounds and voicings. This adds preset data only and leaves the engine and sync markers unchanged.

## What we take, and why

RESON-8 exists to be **the instrument at the rated clock**: 320 MHz at the bootloader's voltages, for battery life and
stability (`../AGENTS.md`, "The rated clock"). Upstream LOOM went the other way — 360 MHz as its stock and a 396 MHz
row in Setup (`7dd965f`) — and that is a direction we never follow. Everything a round decides follows from it:

- **Never: anything that raises the clock or a supply**, or reads, sets or offers one (`APP_CPU_396` stays undefined;
  the bootloader owns both). Not as an option, not off by default in the app.
- **Optimisations come first.** With less headroom than upstream, CPU, SRAM and flash savings are the most valuable
  thing a round brings: each is taken when it measures here, on the unit, with its `dsp_hash` verdict.
- **Fixes, always**, when the defect is ours too.
- **Quality-of-life and ergonomics, valued**: where upstream has solved a page, a knob or a workflow, we take its
  solution ([53](../reson8/53-upstream-capability-programme.md), "The pages are upstream's too").
- **Capabilities only if they fit the rated budget.** Upstream sizes its features against 360–396 MHz; a feature comes
  here when its load, measured on our engines at 320, leaves the demos and the owner's songs clean (`ring … under` 0).
  A capability that only fits with upstream's headroom does not make it, however good. Its load figures are read as
  evidence of shape, never as ours: they are at another clock on another engine set.
- **Sound engines are curated here, not synced**, and CPU at 320 is one of the criteria: an engine earns its place by
  what it sounds like *per point of load*. Upstream's engines (tartan, lace, velvet, tulle, knit, rayon, cane) stay
  n/a unless that curation brings one in as its own design.
- **How a taken capability is ported depends on where it runs** (at landing 6). Audio-path DSP is
  rebuilt in this tree's own shape and measured on the unit, because at 320 the measurement changes what ships (61's
  audit, landing 8's guard trips, rat and rumble over the chorus's bar). Everything else — control-rate and sequencer
  logic, pages, the store's plumbing — is ported **close to upstream's code**: the same names, structures and function
  boundaries, adapted only at the seams this tree forces, each listed with its reason in the landing's design. A hand
  port there buys nothing at 320 and makes every later upstream change to it another landing instead of a near-diff.

A round's table says which of these each commit falls under; a skip names the rule, and "revisit when" names what
would change the answer (a measurement, an owner's decision), never "if we raise the clock".

Two markers per component, and they are different things:

- **Reviewed to** — the upstream head someone actually read, with the date. It moves in the commit that does
  the review, whether or not anything was taken, so the next review starts from there.
- **Ported to** — the upstream head whose content is in this tree. It moves only in the commit that lands the
  port, and only for the commits that were taken; a skipped commit after it stays skipped (its sha is in the
  round's table below, with the reason).

## Where the tree stands

| Component | Upstream | Reviewed to | Reviewed | Ported to / in this tree | The one command |
|---|---|---|---|---|---|
| LOOM (`app/`, the repository root's ancestry) | `charlesvestal/fm1-loom` `main` | `98ba14c6` | 2026-12-24 | **`ceab2db`**, **`b8edf3f`**, **`a308c4f`**, **`0352394`**, **`76eca7c`** on the 2026-11-24 tree: the 183 commits read this round are five taken, one already here another way, and the rest skipped or n/a, each with its reason and a revisit below; then **`3574aca`**, **`541aca7`** ported after the round (landing 1b, below), **`0533455`** (the PSX names) and **`babeffb`** (the shaker) 2026-11-29, **`22b7acd`**, **`49dc1ef`**, **`1482b9e`** and **`b8ddf01`**'s page line inside landing 2 (2026-11-30, below), and **`e3a4e30`** (the diatonic follow) and **`1cd78b6`** (the LFO's speed and the inserts' mixes' CCs) 2026-11-30, and **`e8292bc`** (the keys on time) 2026-12-01, in `main`, and **`072cca2`** (the lock ramps once a block; landing 3) 2026-12-01, in `main` (the merge of `lock-ramps`; [61](../reson8/61-lock-ramps.md)), and **`c3c3abc`** with `5a106c9`'s `seq.c` hunk (a held key's note always ends) and **`0d0644e`** (the weave named above the knobs) 2026-12-01 (round 2026-12-01, below), and **`496ed04`**'s lend only (its `APP_BACKUP_BUF` line; the mirror it made room for is out of scope), adapted: the lender is `proj_stage`, project.c's assembly buffer, because `io_buf` is `plat_store_buf` here and would break restore; the hook is fm1-base `768883c` (`496ed04` pins it as `b0d6d6e`, a pre-rebase hash not in the clone) 2026-12-01, branch `restore-buffer` ([63](../reson8/63-restore-buffer-lent.md)), and **`81d4d21`** (diatonic keeps the notes as played; the conductor's SNAP), **`59d5eef`** + **`0e7a8c5`** (every screen's words; strings for what is here) and **`4de2234`** (the manual's base, and its screen string) 2026-12-03 (round 2026-12-03, below), and **`55147f3`** (any track on any MIDI channel), **`b67204b`** (FILL, LAST and NOT FILL), **`b563300`** (loop a change), **`eedb878`** (the riser), **`0c03d2b`**'s `seq.c` hunk and **`98f1fe3`**'s safety half 2026-12-04 (round 2026-12-04, below), and **MOD as at `0c03d2b`** 2026-12-05 (landing 6, below: **`118ed9c`**, **`b7681e5`**, **`ce0514d`**'s sequencer half, **`63da01e`**, **`2a7a649`**, **`5a5942c`**, **`867b8aa`**, **`cb24f02`**, **`50fa4c3`**, **`8e49f3f`**, **`fdfddc0`**'s `mod_tgt_name`, **`3574aca`**'s `P_MOD` row, **`30032b4`** and **`59d5eef`**'s MOD strings, **`e8292bc`**'s `P_MOD`, **`fdb18f4`**'s MOD tests, **`072cca2`**'s `RT_MOD` and `mod_update` lines, and the manual's MOD paragraphs of **`4498eb1`**, **`82a0fb4`**, **`bc9b433`**, **`4de2234`**), and from LOOM's v0.24 2026-12-05 (round 2026-12-05, below): **`84658b0`**'s pages, **`7575d0a`** + **`55332d1`** (the bar a track opens on), **`786346d`**, **`1ba1b0a`**, **`295b973`** (REC's MODE auto and extend), **`2b77f68`** (Steps follows the take), **`d9e0675`** (a track left lets its keys go), **`fec6ab7`** (the mono steal), **`fb9fe75`** + **`1120f21`** + **`83245cf`** (a kit's black key heard while playing), **`9a172aa`** (TEMPO on Setup), **`6fa858c`**, **`3c38fcb`**, **`6d8728d`** + **`fe4d4c8`** + **`ffa84e0`**, **`74aac00`** (the hints), **`b3b8c7c`** (ld.lld's `-O2 --icf=safe`) and **`aa5a44c`**'s Questions, and **the mod envelopes as at `c45306c`** 2026-12-05 (landing 6b, below: **`4c43de6`**, **`c45306c`**, **`50a0f3a`**, the manual's ENV sentence, "Mod envelopes" and page-table row of `0c03d2b`; `6a2dd6f` and `e50c0d0` need nothing), and all of LOOM's v0.25 2026-12-06 (round 2026-12-06, below): **`2bae88e`** + **`4792ae3`** (a pump on kicks), **`4d3c702`** + **`3329564`** (the arp's gate), **`140b9ab`** (the arp's KEYS), **`78bd10d`** (the LFO's control past four), and **`33901c5`** (a track's group) and **`66a56eb`**'s synth half (Play / Play 2) 2026-12-06 (landing "a track's group", below), and **`4cb74bd`**'s `cold_helpers` (`tools/size_fns.py`) and the variable patterns (**`d016a97`**, **`0273206`**, **`2df5732`**, **`eb608ea`**, **`30c83c6`**, **`a064603`**, **`5188493`**, **`b37fede`**; landing "variable patterns", below; not on a unit yet) 2026-12-06, and **`e6d6a8a`**, **`49c377b`** and **`e1dcb02`** 2026-12-07 (round 2026-12-07, below), and **`3c06ce4`** (the sustain pedal) and **`f5dd18c`** (SEL + PLAY, every sound at once; its synth half rebuilt) 2026-12-09 (round 2026-12-09, below), and LOOM's v0.30's "Both builds" five 2026-12-11 (round 2026-12-11, below): **`7f53fee3`** (REC tapped while playing latches; a held step's CLEAR STEP), **`66d7d811`** + **`ea93e7bb`** (a kit's MIDI notes 36-46, in and out) and **`7c411e07`**'s `pages.c` hunk (the conductor's "keys to", PR #58), and LOOM's v0.31-v0.34 2026-12-12 (round 2026-12-12, below): **`61d9f9ab`** (the arp on the beat), **`defc1f40`** (CC 113-116), **`cf8c86b7`** (OTHER CHANNELS), **`8965f3a1`** (SEL submenus, SETTINGS, the Setup page gone), **`2456c372`**, **`e62a379a`** and `2f2f5864`'s `list_first` (EDIT's order), **`57ad42cc`**'s page names and **`5dc75f90`** (Notes, Output, Feel), and **`397436b2`** (a song keeps the conductor's chord across a scene's bar lines) 2026-12-13 (round 2026-12-13, below), and parts of **`3aacb093`** and **`36f5f59e`** on 2026-12-14 (clock source, rolled chord, labels and UI outlining, round below), and **`3aacb093`**'s five sequencer changes with `d1e649ee`'s sign fixes 2026-12-16 (additive paste, move and nudge, rotate, quantize and Feel, drum lengths; the merge `de43915c` of `loom-v035-seq`, round 2026-12-14 below), and **`2e963287`** + **`2d9b824a`**'s plate half (the plate's lines half floats) 2026-12-16 (landing 1 of 81, [82](../reson8/82-plate-tail.md), below), and **`3e210782`** (the drum filter envelope; its GLO-held hunks with `f363ceec`; its float voice form, not **`12fb38fb`**'s 4-byte one) 2026-12-16 (landing 2 of 81, [83](../reson8/83-drum-filter-envelope.md), below), and **`a552ed2e`** (the time signature) 2026-12-17 (landing 3 of 81, [84](../reson8/84-time-signature.md), below), and **`c69dfbf0`**, **`2a46ab6c`**, **`d1f1981d`** + **`571b4a3e`**, **`44dbf976`**'s reader and **`5f072357`** (no pattern) 2026-12-17 (landing 4 of 81, [85](../reson8/85-no-pattern.md), below); both landed on `loom-meter` and are not yet in `main`, and **`024298d7`**, **`5ecfceaa`**, **`a675e8a1`** (Euclid; landing 5 of 81, [86](../reson8/86-euclid.md)) 2026-12-17, and **`d3c06339`**, **`1f4220d1`**'s gate, **`7c312d88`**'s order, **`1158c677`**, **`d1550a29`**, **`4734f38f`**, **`2d9b824a`**'s jet and **`11ef00c0`** (the gate and the phaser's jet and deep; landing 6 of 81, [88](../reson8/88-gate-and-jet.md)) 2026-12-18 , and round 2026-12-18's (below, 2026-12-18): **`ca220e02`**, **`3f5a8341`**, **`28bb5531`**, **`bdcda0ba`** (with upstream's AUDITION row), **`a543ed69`**, **`130a966c`**, **`550b005e`**, **`48d8e69c`**, **`60b44919`**, **`f062895f`**, **`dd7fd3b9`**'s seq.c, **`0df6fc9b`**, **`9d5adead`**, **`4acea1c1`**, **`cac0c5be`**, **`327d6f3c`**, **`5f622c09`**, **`45e16aed`**, **`f8bdcca4`**, **`1b7661f0`**'s PSX half, **`a05aebd3`**'s LFO half, the manual and help lines of **`b609d235`**, **`3bf8793a`**, **`702a3979`**, **`51c6864e`**, **`10c1aaca`**, and the size work's **`4b22f80b`**, **`adc13b32`**, **`59bfb7cb`**, **`779eb444`**, **`4dbbc8f1`**, **`01134fce`**, and **`fdfddc0`**'s kit half with **`7c5bb50`** (a kit's sends through its own dynamic filter; landing 5 of 90, below) 2026-12-18, in `main`, and **`543e088`**'s slot 1 (Insert 1 holds any effect), **`cb4b5740`** and **`893e17b6`** (landing 3 of 90, below) 2026-12-18, and landing 4 of 90's (2026-12-18, branch `l90-4-presets`, not yet in `main`; below): **`b471084`**, **`3257221`**, **`910bb38`** and **`b7a147e`** (their `loom_presets.py` halves), **`481c9e7`**, **`4a71af8`** and **`2ea25a2`**'s words, and PR #82 (2026-12-18, in `main` (`1248a799`); the design and the section below): **`c5c2a3b2`** (unified BPE+LZ pool, cards, `ACTION_NAME`/`ABOUT`/`DONE`/`UNDOABLE`, `say_*`/`sp_cat`/list/draw literal migration, `midi_cc_name`), **`52db72d2`**'s pick_sets/ask_num/settings-table/action and buffer parts, **`9615860d`**'s compact draw/text primitives, **`a67b418a`**'s `&pats`/`pats.lane` wrappers, **`94af3196`**'s drumline half (`x_post`, `key_post` split), and **`54cb5157`**'s tone-setup/`spu_tick_m`/`spu_derive`/hoist parts, and round 2026-12-19's (below): **`f0d4e8d7`**'s seq.c, RANDOMIZE KIT, lane-shape, PRESETS and "cond" parts with **`2991ed97`**'s test, **`571e292b`** (Strum's cond) and **`81f24644`** (COND's chord name; not its large type), and round 2026-12-19b's (below): **`1f11f414`** (rebuilt in our loop's shape), **`45bf8798`** (no knit rows), **`156ef246`**'s starting kit and **`f32732eb`**; then **`624c6806`**'s SYNC and look-ahead on our loop (below); round 2026-12-21 (below): **`77035354`** + **`f8ad71b3`** (REC CLICK count only), **`09bd914b`** (HOME+K2 fine pattern length), **`34f77406`** (kit held key blink), **`8534f750`** (Stop restores the conductor's chord), **`6295e5c2`** (MOD LEARN stays armed), **`eeaf2f3a`** + **`53cb8182`** (arp converge/diverge, hi pedal), **`fc92b568`**, **`96b54500`**, **`e43785a1`**, **`cb0f427c`**, **`b95c8b64`** (knobs: progress bars, list pills/thumb, indicators, centre fills), **`2ea27c18`** + **`4909a5b3`** (Steps stacked length bars), **`1bb93f07`** + **`5d8165b7`** (Arrange/FX track+engine tags), and 2026-12-22 (round 2026-12-22, below): **`a9afc75c`** (step record: OCT+ ties a held chord), **`722db3c3`** (Throws' keys on one octave and KNOB 4 the master filter; Arrange's selected track filled in, Song and GLO in white; Insert 1's mix to 100 %), **`dc22dba4`** (Arrange's rows 12 px apart, COND/THROW/MOD side by side), **`b4040868`** (effect pages: description clear of the picture, its place at the foot, clearer words, the list place when PRESETS turns), and 2026-12-23 (round 2026-12-23, below): **`ab1e4015`**, **`d1eb0440`**, **`45ef4ca2`**, **`aa66ce18`**, **`5162f00e`** + **`1e3a5e29`** + **`5c3c5916`**, **`ab825b7c`**, **`3aeb8273`**, **`429759be`**, **`b3184b87`**, **`764b1a09`** and **`d5df7f17`** (the LFO's one target list), and 2026-12-24 (round 2026-12-24, below): **`b733cd4c`**'s USB PORT, **`0bf82862`**'s small loops and cache-RAM placement (off) and **`68b855fb`**'s copex in our own headers, and (its second round) **`4854109d`**, **`23536289`**, **`33d9ff05`** and **`ca3ddbd5`**'s six commits | `git -C ../fm1-loom fetch --no-recurse-submodules origin && git -C ../fm1-loom log --oneline 98ba14c6..origin/main` |
| fm1-base (`base/`) | `charlesvestal/fm1-base` `main` | `6701f09` | 2026-12-24 | plus our quarter LED level (`plat_lights_qtr` in `include/plat.h`, `device/plat_fm1.c` and `host/plat_host.c`); **`faa386f`**: `86c494f`, `5905582`, `faa386f` and `e4863fa` ported into the vendored tree (the backup's older versions, the page that follows it, the licensing note; round 2026-11-29 below); `9294c39` (the live mirror) is n/a; then **`97bb325`** (the restore's question told apart) and **`b90ad47`** + **`4f80239`** (a pooled restore staged before the question) 2026-11-30, below; and **`4860f8c`** (the SD card woken before the panel; vendored, inert: no `FM1B_SD` here) 2026-12-06, and **`6716f33`**, **`12f0a0d`** and **`94bfb85`** 2026-12-07 (the backlight, and the SD write's end; round 2026-12-07, below), and **`203198e`** (the backlight a build's choice), **`20c0a45`** (the resource region written through `st_buf`) and **`c191340`**'s device half (USB audio kept up while the flash is written) 2026-12-09 (round 2026-12-09, below), and **`f5e3afd`** (the boot guard), **`6b17864`** (flash windows wait for the second core's job), **`a0acc9c`** (a TRS byte the DMA's count missed), **`2fef3b7`** + **`be20924`** (the battery's average), **`3221b00`** (the 64-bit multiply check's pair), **`2f03579`**'s flash half (`FLS_SLICE_NOW`) and the log halves of **`779f78e`** and **`6af2083`** 2026-12-12 (round 2026-12-12, below); nothing of **`a62027d`** (the card files: a folder listed twice when the FM-1 was busy) 2026-12-13, the card build not being here (round 2026-12-13, below); and **`70a04ea`** (UPKR for boot-packed RAM code and data; `boot_pack = "upkr"` here) 2026-12-17 (below), and **`fe97483`** (Bluetooth audio at its true rate; landing 7 of 81, adapted to `bt_handoff.h`, its kernel the host's only: the device uses the chip's converter) 2026-12-18 ([89](../reson8/89-bt-true-rate.md)), and **`aa90426`** (the Bluetooth MIDI clock), **`c238df3`** (SD wake, inert), **`d5f4cb5`** and **`7a8b5e5`** (the BSP's below) 2026-12-18, and **`e635cda`** (the Bluetooth log line bounded) 2026-12-19, and **`4410400`** + **`f5a9d4f`** (Bluetooth audio's encoder as agreed with the device, why a set-up was refused) 2026-12-23, and **`3fd355f`**'s `plat_usb_alive`, **`1d0a76a`**'s TIMER5 halves and 6 cache ways and **`b38f049`**'s copex in `fastmath.h` (adapted) 2026-12-24, and **`2cd2458`** + **`6701f09`** (the radio's program packed) and **`0dfb143`** with the restore half of **`a214ed5`** (one project by itself) 2026-12-24 | `git -C ../fm1-base fetch origin && git -C ../fm1-base log --oneline 6701f09..origin/main` |
| felucca-bsp (`base/bsp/`) | `hugelton/felucca-bsp` `main` | `c29b169` | 2026-12-24 | **`fdd709f`**, and **`5c56fb5`** + **`34a15b9`** (the gap hook, page programs in suspended windows; round 2026-12-09, below), plus our soft interrupts (`chip/fm1_irq.h`, 5 lines), the quarter LED level (`boards/fm1/fm1_input.h` `fm1_led_qtr` / `FM1_LED_QTR_N`, ~25 % of lit, for the button content lights), the extra-region windows (`loader/ldr_core.c`: X0 closed, X1 opened at `0xEA000`, run B -- spec 2026-12-09-flash-map-n8 §3 -- and `ldr_tail_ok`, the run B sector-tail check before each program, §4; a re-vendor keeps both, and takes the opening from `base/tools/build.py`'s `build_loader()`) and the loader's bounds harness as a suite target; the 2026-11-30 round took nothing of it (`usb_host_raw` has no caller here); and **`90fca9d`** (a CPU1 fault told apart), **`b0f067d`**'s `FLS_SLICE_NOW` and the USB host as at **`135fe4b`** (**`34cfa18`**: two devices behind a hub, the 512 B configuration buffer; the mass-storage class inert, the raw input off by upstream's own switch) 2026-12-12 (round 2026-12-12, below), and **`e522f0f`** (the flash gate sees a running CPU1), **`3c723e7`** + **`e825882`** (the USB host's OXI ONE fixes) 2026-12-18, and **`7b1d4cb`** (the key scan in two halves) and `docs/ACCEL.md` as at **`c29b169`** 2026-12-24 | `git -C ../fm1-base/bsp fetch origin && git -C ../fm1-base/bsp log --oneline c29b169..origin/main` |

The components are vendored directories. **Since 2026-11-24 a round lands here directly** (owner's direction): the merge
is computed in a scratch repository from the upstream commits, resolved by hand, and copied into `base/` and
`base/bsp/`; the fork repositories beside this workspace are read, never merged or rebased, and their own markers
stand where they are. Before that, a round went through them (`fm1-base/RATED-320.md`, `fm1-loom/RATED-320.md`) and
arrived here as a re-vendored tree.

## Running a round ("let's sync")

When the owner says "let's sync", this is the whole job. Ask only where a step says the owner decides.

1. **Work in a worktree, never in the main checkout**, since other work may be in flight there:
   `git worktree add -b sync-<date> .claude/worktrees/sync-<date> main`. A worktree build needs `PI32V2_LLVM` set to
   the main checkout's copy of the release the Makefile pins (`grep 'PI32V2_LLVM ?=' Makefile`), plus `AC79_SDK` and
   `PYTHON` exported. Run one `make test` at a time per tree.
2. **Read the three ranges** with the commands under [Next check](#next-check), each from its "Reviewed to". Read every
   commit's message and stat, and the diff of anything that could be taken. A LOOM commit that only bumps `base`
   belongs to the fm1-base row. Check each change against our tree: a fix is only a fix here if our code has the
   defect.
3. **Sort every commit into one of three lists**, using [the rules above](#what-we-take-and-why):
   - **Ported this round**: fixes, control-rate capabilities, pages, words and the manual, and vendored platform fixes.
     They are ported on the round's branch, close to upstream's code.
   - **A landing of its own**: audio-path DSP (rebuilt in our shape, `dsp_hash` re-based, an A/B run on the unit),
     store or flash-format changes, and anything that needs a design or the owner's ear. Each one gets a row in
     [the to-do](../reson8/TODO.md), or a programme record `docs/reson8/NN-*.md` when there are several, **in the
     round's own commit**. A deferral without a row is lost.
   - **Not taken**: give the rule that excludes it and a revisit condition (no card build here, an engine we don't
     have, a page for a build we don't ship).
   Sort bundles item by item: an effect, mode or page is not an engine. Compare upstream's catalogs (effects, reverb
   modes, extras, LFO targets, the players' shapes) with ours, so that nothing goes missing without a decision.
4. **Report the three lists to the owner and wait for the go** before porting anything. Anything
   in the second list waits for its own go.
5. **Port and verify**: one commit per upstream item or tight group, bringing upstream's scenario tests with it;
   `make test`, `make check` and `make build` (the image and free SRAM against `main`'s); `dsp_hash` 0 differ unless
   the change is meant to move audio. Run `make test-base` once, last, and only if `base/` changed.
6. **Record the round**: add a `## Round <date>` section (the ranges read, the branch, a Taken table with each change's
   kind, the landings of their own, Not taken with reasons). Move "Reviewed to" for all three components, even when
   nothing was taken, and "Ported to" for what was. Update the commands under Next check and the to-do rows.
7. **Merge to `main` when the owner says go.** A round never installs on a unit; a unit run is a separate task.

## What we carry on top (replay this when re-vendoring)

Small and known, which is why a re-vendor is cheap. After the 2026-11-24 round the replay was eleven conflicts in
`base/` and one in `base/bsp/` (each with its settlement in that round's table below):

- `base/`: `device/main_fm1.c`, `device/res.c`, `device/unity.c` — the resource region is read without a
  backup (`FM1B_RES && FM1B_BACKUP`); `host/plat_host.c` — the emulator's `res 0|1` command calls
  `app_ui_init` after the toggle; `tools/build.py` — no JieLi toolchain path (native `PI32V2_LLVM` only, no
  downloads), the package removed once its name is known and before the firmware.json, tool and SDK checks,
  the vendored manifest as the build's source URL,
  `_Alignas(4)` on the generated resource array, `build_id()` hashing the app's generated sources too (`GEN`'s
  `.c`/`.h`: a preset-only change kept the build's number, 2026-11-25); `bta_jobs_flags()` refusing `bt_audio_jobs`
  with its reason (2026-11-28, the round 2026-11-24's finding that `bt_handoff.h` already does what the flag is for);
  and `base/tests/bta_jobs_flags_test.py`, whose "on" cases expect that refusal — replay both together, or the test
  fails against the unpatched `build.py`; and our **native toolchain path** (`PI32V2_LLVM`, `toolchain()`,
  `tc()`'s LLVM arm, `llvm_tool_name`, `llvm_disassembly`), which upstream's own `toolchain = "open"` now duplicates:
  the two build this tree to the same size and SRAM, differing only in the build-id constants (2026-11-28 — the id
  hashes the compiler only while `PI32V2_LLVM` is set); ours stays, so RESON-8 takes a pi32v2 LLVM release on its own
  schedule ([the to-do](../reson8/TODO.md)'s *Done lately*);
  `tools/fm1pkg_make.py` — RESON-8's flash map (`0x97000` pool, `0xDE000` BTIF); `device/uac_mix.h` and
  `device/main_fm1.c` — a block for the Bluetooth feed goes through `uac_bt_block` (the computer's audio, no speaker
  stage: MASTER is put on afterwards, flat and once) and leaves the slide's last gain at the speaker's own, so the first
  local block after Bluetooth starts at MASTER instead of sliding down from the feed's unity (two cases in
  `base/tests/uac_mix_test.c`, streamed and unstreamed; both fail without it); `device/main_fm1.c` and
  `include/plat.h` — the boot's 400 ms wait before the UI is skipped for an app with `APP_SPLASH_FRAMES` (the pluck
  splash animates from the main loop instead: its design
  §5.2); `host/plat_host.c` — the simulated boot draws the app's splash only without `APP_SPLASH_FRAMES`, whose
  frames swallow input for 1.2 s and would eat every scenario's first commands (2026-11-24);
  `device/lcd.c` — the screen's waits on TIMER4 at the panel's minimums, `lcd_init` split so the store's
  checks fill SWRESET's wait, the backlight held until the panel is up (the boot-time plan's Tasks 1–2); and one log
  line of the boot's stages, `boot l… s… b… m…` (TIMER4 ms: the screen's init, the splash,
  Bluetooth started, the main loop; the boot-time plan); `web/fm1ota.js` and `web/fm1ports.js` — the installer's
  timings exported for the tests; `tests/installer_*.mjs`, `tests/run_tests.sh`, `tests/tests.mk`,
  `tests/sim_timing.mjs` — monorepo paths and targets.
  `base/web/` is part of the test surface (`base/tests/*.mjs`, `--demo`'s mirror).
  Since 2026-11-24 also: `device/storage.c` — `st_crc_run`/`st_crc32` from one step function (`st_crc_add` is an
  alias), `plat_store_buf` as the payload buffer, `st_check` (an alias of the paged `st_body` when bounced);
  `bt/br/bt_handoff.h` and `bt/br/bt_acl.c` — the handoff's `pcm[]` 4-aligned for `sbc_pcm_zero`, and upstream's
  `ba_sbc_out` name, so `bt_keep.c`'s contract holds (its jobs are not wired into the handoff: on purpose, and said
  in the file); `bt/br/bt_sbc.c` — `memcpy` declared for the firmware unit (the silence frame uses it);
  `tests/storage_pool_test.c` — `plat_store_buf`'s case under `#if !APP_STORE_BOUNCE`.
  Since 2026-12-05 also, in `bsp/chip/fm1_flash.h` and `fm1_flash_api.h` (owner: fix in the BSP): (1) `fl_jedec_ram`, the boot's first flash command, calls `fls_boot_resume` (new, in `fm1_flash_slice.h`) under `FL_ERASE_SLICED`: if SUS1/SUS2 (status 0x35 & 0x84) is set it sends Program/Erase Resume (7Ah), throws two status reads away (WIP is set "immediately", a read in the same instant may lag) and waits out the erase (500 ms bound); a part still busy then is ended by `fl_reset_busy` (the existing rule: never back to XIP busy). A reset (crash, watchdog) mid-erase leaves the part suspended, which would ignore the next erase command and show WIP 0, an erase taken as done on a dirty sector. A resume is sent **only** to a part that shows SUS: the Puya datasheets reachable (PY25Q128HA V1.2 §10.43 p.85, P25D32SH §10.37; the P25Q80H's own and the UC25HQ80's could not be fetched) say 7Ah sets WEL and WIP and clears SUS, and say nothing of 7Ah with SUS = 0, so no ignore-when-idle behaviour is assumed (another vendor's sheet, AiT A25S16, says it is ignored). The slice header's other resumes (an erase ended as the suspend came) already rely on that and are read back. `tests/flash_slice_test.c` has the cases (left suspended: the erase is "done" and dirty; the boot resume finishes it; idle part sent nothing). (2) `fl_erase4k_sliced` reads back also when one window ended an erase that was not
  held (`!j.held`), as a suspended part ignoring the erase command looks exactly so (a real erase takes milliseconds);
  an erase waited out whole is not read back. (3) a hook `FL_ERASE_JOB(j)` (default nothing) after the erase's windows, which
  unity.c uses to keep the most windows one erase took and the suspends with no SUS bit, for the `erase` log line.
  Since 2026-12-05 also: `device/main_fm1.c` and `device/unity.c` — the sliced `data_erase` counts its calls and its
  longest windows sum (`flash_sliced`, `flash_sliced_us`, declared in unity.c beside `flash_held`; about 8 lines), for
  RESON-8's `app_log` "erase" line: nothing an app could read said how many erases ran sliced.
  Since 2026-11-27 also: `tools/build.py` — the 64-bit multiply beside a load was an **error**, not a note (the CPU
  fault of `bsp/docs/CPU.md`; `fm1.toml mul64_check_skip` named a function whose pairing is established, `vsnprintf`'s
  built in); **retired 2026-12-16** (owner): `mul64_near_loads`, its call and `tests/mul64_note_test.py` removed, as
  the fault was seen on fm1-radio's unit with JieLi's clang at 360 MHz and not on unit 1 with pi32v2 LLVM at 320 MHz, the
  cause (compiler, clock and rails, or the chip) not known (the CPU.md line below). The open toolchain's `OPEN` branch kept beside our native-LLVM one in `use_docker()` and `tc()` (the
  `cc` -> `clang` rewrite ours whenever `PI32V2_LLVM` is set), and `build_loader()` closing the extra regions
  (`-DLDR_X0_HI=LDR_X0_LO -DLDR_X1_HI=LDR_X1_LO`: see the BSP's line below); `bt/br/sbc/sbc_dct.h` —
  `SBC_MULT_32_16_SIMPLIFIED` through a `noinline` helper (`sbc_mult_32_16`; since 2026-12-02 its product in exact
  32-bit arithmetic and inlined: no 64-bit multiply left to keep from the loads, the same stream, `bta` 8.53 → 7.63 % on
  unit 1, `docs/reson8/68-shared-path-programme.md`); `bt/br/uECC.c` — `muladd`'s product
  through `uecc_mul_wide` (both: the same arithmetic, the same samples, the multiply out of the loads' way);
  `tests/run_tests.sh` — the Wi-Fi sub-suite as one `run wifi` target (called unconditionally, every `ONLY=` run of
  another test re-ran its eighteen, and `make test-base -j` had several targets writing its one directory at once), and
  the BSP's loader bounds harness as `bsp-ldr-bounds`, which the suite never ran before; `device/main_fm1.c` — the
  `cpu_396` block vendored and off (`APP_CPU_396` is not defined here) beside the rated clock's own comment,
  `update_sysex_end()` at the update's start, `usb_net_boot()`, and the pre-update clock restore under either route;
  `host/plat_host.c` — `wifi_own_forget()` in the host's boot.
  Since 2026-12-10 also, the SBC encoder's per-frame cost (the same stream, pinned): `bt/br/sbc/sbc_encoder.c` — the scale
  factors by a count of leading zeros (the least c with max <= 2^(15 + c), what AOSP's search finds) and the joint decision
  without its sum and difference arrays, both fewer instructions a frame; `sbc_packing.c` — the quantizer set once a subband
  a frame, its product exact in 32-bit arithmetic (no 64-bit multiply beside the loads), the bits written through a word, the
  CRC four bits at a time; `sbc_analysis.c` — the window's sums local, so no store and reload; `bt/br/bt_sbc.c` — the DCT
  inlined into the filter in the flash build too (the unread Y[12] no longer computed), and `sbc_ram` on: the filter
  (`SBC_HOT`, minsize, it calls nothing) in RAM, 1,792 B of RAM code; `tools/build.py` — the stack check writes `bt_sbc.opt.ll`
  beside the object, as it does the app's units, so `tools/stack_depth.py` can follow `SBC_Encode`'s call through the
  pointer into the RAM filter (the RAM build had failed that check, "indirect, all taken"); `tests/bt/bt_sbc_test.c` — the
  stream of 24,960 frames of hostile input (full-scale noise and squares, every bitpool 2..53, 44.1 and 48 kHz, joint and
  stereo, the bitpool switched mid-stream) hashed (`SBC_PINNED`), taken on main's encoder: any later change must keep the
  bytes; `bt/br/sbc/sbc_dct.c` — the last odd-part difference `(x1 - x3)` taken in unsigned arithmetic (a full-scale square
  drives it past -2^31, signed overflow in AOSP's code, on main too; the same bits). Unit 1, 2026-12-10, one run each, `bta`
  (long_exp / rainysunday): 7.69 / 7.79 → 5.58 / 5.52 %, the tail alone 6.85 / 6.95; `aud all` means 75.76 / 75.22 → 75.30 /
  74.70 %. RAM code +1,792 B, kept on the owner's word (soft: under 2 KB, one run): the ledger row in
  [70](../reson8/70-ram-for-cpu.md).
  Since 2026-12-24 also: two BLE driver fixes, after fm1-rust's `fc7c25c` and `89ff5ac` (`fm1/src/bluetooth`, a Rust port
  of this driver), written here in our own form; upstream has neither at `6469d98`, so a re-vendor keeps ours until it
  does. `bt/ble/ble_hw_wl82.c` `hw_event_service`: column 3 reads 0 for event 65535 as well as before the first event, and
  only the second is skipped now (a change due at event 0 was made one event late). `hw_link_open` rewrites the memory the
  engine works in, so it waits up to a scanning window (40 ms; was 200 us, then on regardless) and refuses the link if
  the engine is still busy: nothing is written, `ble_hw_stat.refused` counts it, `device/bt_own.c` logs `radio busy: link
  not started`, and the next start asks again (fm1-rust gives the radio up until a reset). `tests/bt/ble_driver_test.c`
  `counter_wrap` and `engine_stuck` hold both. No clock or supply code is involved.
  Since 2026-12-01 also: the radio's VM reader removed (`bt/ble/ble_vm.c`, `bt/br/bt_inq.c`'s scan arm, `bt/ble/ble_vm.h`
  → `bt/ble/ble_rf_trims.h`, `tests/bt/ble_vm_test.c`): no RESON-8 path reads it, the trims are fm1-base's constants
  (`bt_own.c` `OWN_TRIMS`; `bt_inq.c` now refuses a build without `BTI_RADIO_TRIMS`); the emulator tooling under
  `tools/bt/` stays as the radio table's provenance
  (the slot's design).
  Also 2026-12-01: `tools/fm1pkg_make.py` `flash_image` lays the app area out at its `slot` (the app's bytes, `cfg_tool`'s
  place, the `app.bin` and `cfg_tool.bin` entries) and `PRCT`/`CODE` is `0 .. app_hi` — upstream's form restored (lost in
  `93aaaad0`: a bigger `app_end` packed an unbootable `app.bin`, silently; `tests/host/flash_image_slot_test.py` locks it);
  a re-vendor takes upstream's as it is. Our `VM` and `BTIF` descriptors stay ours (the flash map line above).
  Also 2026-12-01: `tests/ldr_test.c` takes `FL_APP_END` (default `0x93000`) where it had `0x93000` written four times,
  so our `update-loader` run builds the loader at our slot and compares the whole app area; and the vendored BT docs
  (`docs/bt/BLE-HW-FACTS.md` §14.3, `docs/bt/BLE-STACK.md` §8.2) and `tools/bt/ble_vm.py`'s docstring note that
  `ble_vm.c` is removed here.
  Also 2026-12-01: `tools/stack_depth.py`'s level 2 (`ISR_LEVELS`, now "BLE / render (2)") lists the render's soft
  interrupts `isr_soft0` and `isr_soft7` beside the radio's (`ring_soft` runs at the radio's priority,
  `device/main_fm1.c` `RING_SOFT_PRIO`), and `tests/stack_depth_test.py` checks that a render deeper than BLE moves
  the figure; upstream's misses them (same file). A re-vendor keeps ours until upstream has it
  (the stacks' plan).
  Also 2026-12-01: `tests/backup_test.c`'s `BACKUP_TEST_APPBUF_STORE` variant (the store's own buffer lent: a restore
  refused at the first object it stages) and `tests/run_tests.sh`'s `backup-appbuf-store` and `backup-appbuf-noroom`
  (the pool's fallback with a lent buffer), and `include/plat.h`'s `APP_BACKUP_BUF` entry: its example lender is
  `app_buf` (was `io_buf`, the wrong lender here) and it says never `plat_store_buf` or an alias of it, from the
  restore's buffer ([63](../reson8/63-restore-buffer-lent.md)). A re-vendor keeps them.
  Also 2026-12-01, from that plan's review: `tools/stack_depth.py` reads a word table's base in the native
  disassembly's form too (`rN = V <immediate>`, `WTAB_IMM`: before it, no table was recognised in an LLVM build and
  its words were decoded as code, an overcount); a bounded cycle is unrolled to its bound (a bound is how many times a
  function can be on the stack; before it, a cycle through several functions counted one pass, and the cache kept the
  figure computed with its back-edge cut), with a result kept only where none of the bounded functions it met is on
  the path; and a call to a named target that is no function is `unresolved`, which `tools/build.py stack_check`
  fails on (a local `.L` label stays a note). `tests/stack_depth_test.py` has a case for each. Upstream's `stack_depth.py`
  (the `../fm1-base` clone) counts cycles and unknown calls the old way; the table form matters only to an LLVM
  disassembly (JieLi's objdump names the load), so to its `toolchain = "open"` builds. A re-vendor keeps ours.
  Also 2026-12-05: `tools/stack_depth.py`'s mask-bounded tables follow a spilled index -- a word stored to a frame slot
  and loaded back before the `tbb`/`tbh` (`SLOT_ST`, `RELOAD`; a byte, half or word store into the slot, or a move of
  `sp`, forgets it): the playhead's frame copy (`app/pages.c` `step_drawn`) moved `draw_page`'s registers so LLVM spilled
  a `& 0x3` index, and the check failed on "tables' ends" with no deeper stack; `tests/stack_depth_test.py` has the
  spill and each way the slot is forgotten. A re-vendor keeps ours.
  Also 2026-12-20: `tools/stack_depth.py`'s word tables bounded by a mask on the index before the indexed load
  overwrites that register (`masked_entries`: `r0 = r11 & 0x3`, `r0 = [r1+r0<<2]`): `tp_info_par`'s four-entry table
  decoded as `call r4` and read as an indirect call, dragging in outlined helpers and cycles; the test keeps the code
  after the table, and the local change now reads the ELF's `.symtab` for the data ranges: OBJECT ranges and the
  `.Ljta*` word tables are bounded from symbols, branch targets and entry words, with the bound proofs
  (`if (rI > N)`, `table_entries`, `masked_entries`) kept as cross-checks. `tools/build.py stack_check` and
  `tools/c1_stack.py` pass `elf_layout` and report `TableError` as `tables' ends`. A re-vendor keeps ours.
  Also 2026-12-05: `device/gfx.c` has an x offset, `cv_ox` (as `cv_oy`; `cv_begin` zeroes it), applied in `cv_pset`,
  `cv_rect` and `cv_text`: RESON-8 draws a Steps cell into a canvas of its own at the cell's place, so the playhead's
  cells reach the panel in one transfer each, not in the main area's three 40-row bands (`app/pages.c`
  `cells_alone`). A re-vendor keeps ours.
  Also 2026-12-05: the panel's scan line read back. felucca-bsp `boards/fm1/fm1_lcd_hw.h` `fm1_lcd_read` (after a
  command, n bytes in on the data wire: SPI1 CON b12 with PC10 an input, at a read's clock, then out again);
  `device/lcd.c` `lcd_scanline` (RDSCL, 0x45: the 16 bits after the panel's dummy bit; on unit 1 it climbs ~20.7 lines
  a ms over 344 lines a frame) and `lcd_blit_clear` (a small blit waits while the scan is in its rows, at most 5 ms);
  `device/gfx.c` `cv_blit_clear`; the host's `lcd_blit_clear` sends at once. The FM-1 has no TE line: a Steps cell
  written while the panel scanned it showed split top and bottom for a refresh. A re-vendor keeps ours.
  Also 2026-12-23: the panel's transfers queued. `device/lcd.c`: a full-width blit that goes on where the one before ends
  waits behind it (`lcd_q`, four entries, one RAMWR), and TIMER5's tick starts it when the DMA is done (`lcd_tick`, called
  in `fm1_timer5_irq`; not SPI1's own interrupt: the tick is already above the render, and an SPI1 interrupt above it once
  silenced USB MIDI, `sd_ahead.h`); `lcd_sync` drains the queue and works with interrupts off; `lcd_wait_px` waits for the
  transfers that read given pixels; `lcd_mark` times a redraw to its last transfer's start. With `FM1B_SD` nothing is
  queued behind another. `device/gfx.c` `cv_begin` takes the buffer in turn and waits by `lcd_wait_px`, in place of the two
  halves; `boards/fm1/fm1_lcd_hw.h` `fm1_lcd_done`, `fm1_lcd_ack`; `tests/lcd_queue_test.c` and `.sh`. Why: a song's
  render let one 20-row transfer out a block, a list's redraw 68 ms against 20 stopped. A wait takes the queue's end once
  (`lcd_turn`'s t): read again after the tick had emptied the queue, it polled out 4,000,000 times, 1.7 s on unit 1
  (build `C896F20C`). `lcd_late` and the log's `lcd late` line count such waits (`fm1_lcd_regs`). A re-vendor keeps ours. `device/bta_retry.h` `bta_stream_say` and
  `device/bt_own_audio.c` log Bluetooth audio's link starting to stream (to the remembered name, else the address)
  and ending; `tests/bta_retry_test.c` covers the line.
  Since 2026-12-05 also: `tools/build.py` `tc()`'s native LLVM arm appends `FM1B_OPEN_CFLAGS` to clang and
  `FM1B_OPEN_LDFLAGS` to ld.lld, as upstream's open-toolchain arm (`open_tool`) does, so LOOM `b3b8c7c`'s defaults
  (`-faddrsig`, `-O2 --icf=safe`, set in our `tools/build.sh`) reach this tree's build. A re-vendor keeps the two lines
  while our native arm stays.
  Since 2026-12-12 also: `device/unity.c` sets `FELUCCA_USB_HOST_RAW 0` (upstream's `APP_USB_HOST_NO_RAW`, always: the
  raw input has no caller here; until this round the BSP's raw ring was deleted by hand), and takes `2f03579`'s
  `FLS_SLICE_NOW` without its stepped erase (`plat_data_erase_begin/_more`, `pe_finish`; felucca-bsp's
  `fl_erase_stepped_end` likewise left out: the card's, no caller). A re-vendor takes them when a caller arrives.
  Since 2026-12-09 also: `device/main_fm1.c` — `fm1_main`'s `supply_t` (when the supply was last read) is declared
  under `APP_BATTERY_RAW`, beside its only use: an app without it (RESON-8) built with an unused-variable warning.
  Since 2026-12-16 also (round 2026-12-16): `device/bt_own_audio.c` and `tools/fm1_remote.py` — a `FM1B_BT_LOG` build's
  reboot is `bta 32` (was 11), so upstream's `bta 11/12/13` (`FM1B_BT_STATS`, `bt_stats.py`) keep their numbers;
  `bta_owed` and `bta_caught` always 0 (`bt_catch` is not vendored: inert under `FM1B_AUDIO_RING`); `bt/br/bt_page.c`'s
  `#error` on `FM1B_BTA_BUFFER` was retired 2026-12-18 by `fe97483`'s landing (the stream is at 2499 of 2500, as
  `bt_pace.c` paces; `bt_audio_buffer` stays unset). `bt/br/bt_ltx.c`,
  `tests/bt/bt_ltx_test.c` and `tools/bt_stats.py` are upstream's byte for byte. A re-vendor keeps the three.
  Upstream's (the `../fm1-base` clone, `2bb8e74`) declares it unconditionally. A re-vendor keeps ours until upstream
  has it.
  Since 2026-12-18 also (fm1-base `fe97483`, landing 7 of 81, [89](../reson8/89-bt-true-rate.md)), **a deliberate
  divergence**: upstream converts in the feed's loop (`bt_rate_put` a frame); here the block is converted where it is
  encoded (`bh_take`, core 1), and on the device by the chip's converter (`chip/fm1_src.h`, above), not upstream's
  kernel, which is vendored for the host and its tests only. `bt/br/bt_rate.c` — upstream's kernel as at `fe97483` with
  one line changed: `bt_rate_step` reads `BR_TAPS[s->step + 1u][t]` instead of `h[BR_N + t]` (a pointer crossing one
  row into the next is undefined); `tests/bt/bt_rate_test.c` as upstream's. Ours: `bt/br/bt_rate_block.c` (the device
  drives the converter, the host the kernel, in place), `bt/br/bt_rate_hw.c` (the queue a block behind, the bounded
  wait, the reset after a dropped block) and its test `tests/bt/bt_rate_hw_test.c`, `tests/bt/bt_handoff_rate_test.c`.
  `bt/br/bt_handoff.h` — `BH_RATE` and the carry (`BH_CARRY`, `c`; one or two units a block), `one`/`blk` counted in
  `bh_put`, `BH_RATE_DROP` beside a dropped block's `c = 0`, and a take abandons a block dropped during its rate step or
  encode; `bt/br/bt_acl.c` — upstream's `bt_rate.c` include and `ba_rate` not taken, `bt_rate_init(&ba_rate)` as
  `bt_rate_reset()` at the same place, `BH_RATE` and `BH_RATE_DROP` beside the handoff's hooks, `bta_lat_t` gains the
  carry's mean and `BT_RATE_LAG`, `ba_hand` in `.spare` (`BT_SPARE`, was `BP_MQ_ATTR`; the queue keeps `BP_MQ_ATTR`);
  `bt/br/bt_sbc.c` — `bt_rate_block.c` included after `bt_sbc_encode` (the `-O2` unit); `bt/br/bt_sbc.h` —
  `bt_rate_reset`, `bt_rate_block`, `bt_rate_drop`, `BT_RATE_LAG` (the device's an estimate), `BT_SPARE`;
  `device/main_fm1.c` — `aud enc0` gains `one/blk/waits/left/timeouts`, snapshotted and cleared under `irq_save()`;
  `device/bt_own_audio.c` — the 2499/2500 `_Static_assert` on `fm1_audio.h`'s clock; `tests/bt/run.sh` — `TLIBS`,
  `bt_rate`, `bt_handoff_carry`, `bt_handoff_rate`, `bt_rate_hw`. A re-vendor keeps the divergence and takes
  upstream's kernel changes for the host. The K2 kernel (`spike-bt-rate-q15`, `spike-bt-rate-ram`) is not here.
  Also 2026-12-09, for RESON-8's CPU1 stack check (`tools/c1_stack.py`, now built on these): (1) `tools/stack_depth.py`
  `parse` ends a table's reach at its own section (an address lower than the last: `.ram_text` after `.text`). Before
  it, the flash's last table of words or unbounded `tbb` skipped the RAM code whole, so every function there read as
  0 B with no calls: CPU0's interrupt stack read 3,852 B where it is 4,608 B (the render's soft interrupt through
  `master_process_core`, RAM code; still under the 5,120 B stack, under the check's margin). (2) `analyse` returns its
  `callees` and live `notes`, so another root's check can walk its own tree. (3) `stack_ir.py` counts a function only
  declared (assembly) as a pointer's target, by its declared signature, and `stack_depth.py` drops the hardware's
  entries (`HW_ONLY`, as for the all-taken fallback) from the IR's targets: before, a pointer to an assembly function
  reached nothing. `tests/stack_depth_test.py` has a case for (1) and (3). Upstream's (`2bb8e74`) has neither; it
  has `.ram_text` too, so a re-vendor keeps ours until upstream has it.
  Also 2026-12-10, for RESON-8's seeded second core (the data-centric render's step 1, `app/host.c`):
  `host/plat_host.c` — `plat_host_script`, the script run (`argv[1]`, set in `main` beside `plat_host_dir`), by
  which `LOOM_MIX_DUMP`'s `.idx` names its case; `tools/build.py` — the host simulator's link adds `-pthread` on
  Linux only (`LOOM_C2_SEED` runs the second core as a thread; macOS needs no flag). Upstream has neither; both are
  host-only (no device byte), and a re-vendor keeps them.
  Also 2026-12-10 (step 1, the Bluetooth host): `tools/build.py` — `FM1B_BT_AUDIO_SIM=1` in the environment turns on
  `bta_sim()` like `bt_audio_sim = true`, and `build_host` then writes `app/build/host-bt/` beside the plain host's
  `app/build/host/` (the shuffle test runs both). Host-only, no device byte; upstream has neither, and a re-vendor
  keeps it.
  Since 2026-12-18 also (done directly, no design or plan): **a restore with the host's proof
  commits without the question.** `device/backup.c` — the restore request (cmd 0x41) may carry a third u32, the tail
  of the host's backup of the store it overwrites (the CRC-32 of that file but its last 4 bytes); `bu_store_crc`
  computes the tail a backup would send now from the flash, after staging, and when the two are equal `restore_rx`
  commits without `rs_ask` (and without the `RS_ASK_ADDR` read); else it asks as before, and an 8-byte body (an
  older host, the web page) is unchanged; playing is STOP FIRST as before. `bu_head`/`bu_rec` are `bu_next`'s head
  and record, shared so the two figures cannot drift. The reason: the question protects a store nobody has a copy
  of, and a host that sends the current store's figure holds that copy, so nothing is lost that cannot be put back.
  Not the whole file's CRC-32 (the figure first asked for): a file ending in the CRC-32 of what precedes it has
  CRC-32's residue, `0x2144DF1C`, for every backup alike; and the tail depends on the records alone (the head ends in
  its own CRC-32 too), so a backup flagged as taken while playing proves the same store. `device/main_fm1.c` — the
  restore arm takes the 12-byte body too. `tools/fm1_backup.py` — `restore` sends a MIDI Stop first
  (`fm1_install.py` `MidoLink.stop`), backs the FM-1 up to a file it keeps and names (the way back: `--way-back`, or
  `build/backups/<time>/before-restore` under the working directory, as the project's other backups) and sends that backup's tail as the proof; `--proof BACKUP` takes it from
  a backup already held, `--ask` sends none; a firmware that ignores a 12-byte request is asked again without the
  proof (after `DELAY["first_proof"]`, 10 s with no read: a firmware slow to its first read is not sent a second,
  proofless request while it serves the first). Tests: `tests/backup_test.c` (every variant: matching, no question and `rs_ask` never called, then the held
  backup back the same way; stale after a save, asked; none, asked; playing, STOP FIRST), `tests/backup_tool_test.py`
  (the way back kept, a stale proof asked, `--proof`, `--ask`, the MIDI Stop, an older firmware), and
  `tests/backup_record.py` recording with `--ask`, the web page's own protocol (the page sends no proof). Also
  (owner, same day): edits the app holds unsaved are in no backup, so a matching proof is asked all the same when
  the app says it holds some — `backup.c` `rs_unsaved`, `unity.c` calling the optional app hook
  `app_backup_unsaved()` when `APP_BACKUP_UNSAVED` is defined (none held otherwise: other apps unchanged), `plat.h`
  documenting it; `tests/backup_test.c` checks that a matching proof with unsaved edits is asked and HOME changes
  nothing. `tools/fm1_remote.py`'s docstring names RESON-8's settings frame (`F0 7D 4C 52`, the app's own, taken
  by `app_sysex`: no platform code) beside the platform's heads, so a later platform head does not take it. Upstream
  has none of it; a re-vendor keeps ours.
- `base/bsp/`: our soft interrupts (`chip/fm1_irq.h`, `fm1_irq_soft_pend`/`_clear`); since 2026-11-27 the extra
  regions' windows are a pair of defines (`loader/ldr_core.c` `LDR_X0_LO/HI`, `LDR_X1_LO/HI`, `ldr_xres_window`, and
  `ldr_xres_len` counting a refused region as 0) so this tree's loader build can close them; `tests/ldr_bounds_test.c`
  has the `LDR_XRES_CLOSED` configuration that proves a package's entries cost an install nothing and leave
  `0xE7000..0xE9FFF` alone; and `tests/run_ldr_bounds_test.sh` runs it as the fifth config with `LDR_BOUNDS_SAN=none`
  to leave the sanitizers out. **Superseded 2026-12-09 (flash map N = 8, merged 2026-12-15): the windows are no longer
  both closed.** X0 stays closed and X1 opens at `0xEA000` (`-DLDR_X1_LO=0xEA000u`, `build_loader()`), exactly run B in
  USR, and `ldr_core.c` gained `ldr_tail_ok` (a run B sector whose bytes at +0xF06/+0xF07 are a bit-subset of "A"/"T"
  stops the write before it is programmed; spec 2026-12-09-flash-map-n8 §4), called at both programs of `ldr_xres`.
  A re-vendor keeps both, and the `LDR_XRES_CLOSED` configuration above covers X0's closing only. Upstream's
  `f9f0609` replaced the fork's `install_fast_test.py` fix (`1bf4367`) in the 2026-11-24 round.
  Also 2026-12-01 (AUDIO TO, the design): `chip/usb.c`'s
  10-channel input (`UA_MC`) takes `FELUCCA_UAC_MEM`: the ring is a block the app lends (`uac_mem`, `uac_mem_bytes()`
  = `UAC_MEM_IN`, 15,360 B at 10 channels with the output off), 0 until lent, and without it the input sends silence
  packets and `uac_ch_frame` returns `NULL`; each user reads the pointer once (`UA_MC_RING`). Upstream's `#error`
  ("FELUCCA_UAC_MEM lends the ring of the stereo or FELUCCA_UAC_CAPTURE input") is removed; with the option off the
  ring is the static `ua_ring_s` and the code is as it was (`ua_clear_app` takes the ring and is always inlined: +40 B
  of text in `uac_render_start`, nothing else). `tests/uac_test.c` `test_tap_mem` (unlent, lent, taken back mid-run
  and freed under ASan, lent again) runs in `run_usb_host_tests.sh` as `-DTEST_MEM=1 -DTEST_CH=4 -DTEST_TAP=1` and
  `-DTEST_MEM=1 -DTEST_CH=10 -DTEST_TAP=1 -DTEST_OUT=0 -DFELUCCA_UAC_DEEP=1`; `tests/uac_mix_test.c` reads the
  static ring as `ua_ring_s`. A re-vendor keeps ours.
  Also 2026-12-01 (AUDIO TO), the base's half of the lend: the hooks are upstream's (`cab98a3`; the row of the USB audio band
  below), and what is ours is the host's stand-in: `plat_usb_audio_mem` records the pointer and counts the lends
  (`sim_usb_mem(&lends)`, declared in `include/plat.h` under `PLAT_HOST`; `plat_usb_audio_mem_bytes()` is 0 there, the
  host has no ring), a host boot (`boot()`: `reboot`, `crash`, `power`, the app's restart) clears both, and the script
  words `usb record` / `usb stop` set the stand-in's `in_alt` (`plat_usb_audio_stats`). `plat_usb_audio_stats` fills the
  input's fields only (`usb_audio_out` is off here). A re-vendor takes upstream's hooks and keeps the host's record.
  The same `boot()` also clears the stand-in's `in_alt` (`usb_in_alt = 0`): a host boot stands in for a power-on, which
  re-enumerates at alt 0, so a `usb record` does not survive a `reboot`.
  Also 2026-12-10 (the data-centric render, step 3; the owner's word): `chip/fm1_fpu.h`, a new header, the BSP's only
  local addition beside the soft-interrupt helpers — `fm1_ftoi_even()`, the FPU's `ftoi (even)` (round to nearest,
  ties to even, saturating) as inline asm, which LLVM never emits (`lrintf` and its kin become a library call) and
  which the BSP holds because inline asm lives there. RESON-8's integer sinks convert through it (`app/dsp/fixq.h`
  `fq_cvt`). Upstream has no such header; a re-vendor keeps it.
  Also 2026-12-18 (the owner's word): the same header gains the math coprocessor's `copex` — `fm1_cx_sincospi()`
  (op 16: sin and cos of pi x), `fm1_cx_exp()` (op 22) and `fm1_cx_ln()` (op 23), with `fm1_cx_in()` and
  `fm1_cx_word()` to move a float's bits in and out of the register pair — as inline asm, in the forms the AC79 SDK's
  `cpu.a` (`math_fast_funtion.c.o`) uses, measured on unit 1 that day. `app/dsp/qmath.h` takes them on the device
  (`__PI32V2__`) for its exp, log, sine and tanh forms; the host keeps its own. A re-vendor keeps them with the header.
  Also 2026-12-18 (landing 7 on the chip's converter; the owner's word): `chip/fm1_src.h`, a new header — the AC791N's
  sample-rate converter (`JL_SRC`, 0x14300), one job at a time: `fm1_src_start`, `fm1_src_done`, `fm1_src_end`,
  `fm1_src_stop`, two channels at 2500 → 2499 (the register use read from the AC79 SDK's `cpu.a` `src.c.o`,
  Apache-2.0). Its one caller is `bt/br/bt_rate_block.c` on the device
  (`docs/superpowers/specs/2026-12-18-bt-rate-hw-src-design.md`). Upstream has no such header; a re-vendor keeps it.
  Its barriers (2026-12-18, review minors of record 89): `csync` before the start bit; at a job's end `ssync`, then
  the lengths before CON0.
  Also 2026-12-10 (the owner's word: the claim that the second core misreads shared RAM, keremimo/melodee#17 and
  charlesvestal/fm1-x0x#10, came from dual-core firmwares at 360 MHz before they raised the rail; it is a false report
  for these units, which run 320 MHz at the bootloader's rails): the comments and docs that assert it as fact are
  reworded to say what the check word and the retirement check, with the mechanisms, `FM1_CPU1_MISREAD` and the
  `misread` field kept as identifiers. Files: `base/bsp/chip/fm1_cpu1.h`, `base/bsp/NOTICE` (a plain credit),
  `base/bsp/docs/EXPERIMENTAL.md`, `base/bsp/examples/hwtest/README.md`, `base/tests/stack_c1/fm1_cpu1.h`,
  `base/bt/br/bt_handoff.h`, `base/bt/br/bt_keep.c`, `base/tests/bt/bt_keep_test.c` (comments only), `base/docs/SECOND-CORE.md`,
  `base/include/plat.h` (comments), `base/tools/build.py` (a comment). A re-vendor replays them as wording only.
  Also 2026-12-16 (the owner's word: the upstream authors' conclusions are not facts here until measured):
  `base/bsp/docs/CPU.md` and its row in `base/bsp/README.md` rewritten. The October 2026 crash (a register a bit off
  beside 64-bit multiplies among 16-bit loads) was one unit with JieLi's clang at 360 MHz, and its tests do not tell
  the CPU from that compiler or that chip from others; on unit 1 the same shape built by pi32v2 LLVM 23.1.7-4 at 320 MHz ran about 32 minutes, 873,580 checked
  passes, 0 wrong, no crash (branch `probe-mul64`, build `81618D7C`, never merged). The page keeps the October table as
  what was seen and drops "keep 64-bit multiplies out of line". `tools/build.py`'s check and the workarounds it asked
  for (the sequencer's `noinline` divisions, the SBC product in 32-bit arithmetic) are retired by their own changes
  (branch `mul64-retire`); the comments at the helpers kept elsewhere (`chip/usb.c`, `link/link.c`, `bt/br/uECC.c`,
  `bt/br/sbc/sbc_packing.c`, the porting skill, the Wi-Fi notes) say what was seen instead of a fault. A re-vendor keeps
  our page and our wording.
  Also 2026-12-18 (the owner's word: no build output under `app/`; `app/build` had grown to 9.4 GB, 8.8 GB of it the
  tests' outputs, and every search of the app's sources read it): `tools/build.py` writes to `FM1B_OUT` in place of
  `APP_DIR/build` when the environment sets it (`out_dir()`, used for `OUT` and by `--publish`), and
  `tools/firmware_json.py`'s `targets()` takes that directory (`out=`). Unset, the build is upstream's to the byte.
  RESON-8's `tools/build.sh` sets `FM1B_OUT` to the repository's `build/app`; the `"build" not in parts` filters in
  `mmio_check` and `build_id()` stay as upstream wrote them (they find nothing now). `make_site.py`, `publish_site.sh`
  and the base's own test apps and template keep `APP_DIR/build` (RESON-8 publishes through `tools/make_pages.py`).
  The edit moves `LOOM_BUILD` (`tools/gen_build.py` hashes `tools/build.py`); the image's code, `FM1B_BUILD` and every
  other byte are unchanged. A re-vendor keeps `out_dir()` and the `out=` argument.
  Since 2026-12-20 also (the USB and Bluetooth audio level choice,
  the design): `device/uac_mix.h` — `uac_render_gain` (the
  block's gain: the destination that can use the setting decides, Bluetooth's mode while the feed is ready else
  USB's) and `uac_bt_local` (an unstreamed unity Bluetooth block gets MASTER on the flat; a follows-volume block was
  already rendered at MASTER and is left alone), and the Bluetooth feed's level mode in the file's comment;
  `device/main_fm1.c` — both render paths (`ring_app`/`ring_out` and `render_block`) carry `bt_feed` (the feed is
  ready) beside `bt_unity` (the feed is at full level), render and put MASTER through the helpers; `device/audio_ring.c`
  documents the per-block flags. `device/plat_fm1.c` and `include/plat.h` — `plat_bt_audio_full` beside
  `plat_usb_audio_full`; `host/plat_host.c` — its stand-in and `bt_audio_full` expect. `uac_render_gain` remembers
  forced unity, not the knob position: on the transition to Bluetooth following MASTER it calls the `APP_GAIN_REBASE`
  hook (`include/plat.h`) so the app's glide starts at MASTER instead of fading from unity, even on reconnect.
  `tests/uac_mix_test.c` — `bt_levels()` (all eight gain combinations and both `uac_bt_local` branches); the app's
  `tests/host/engine_slot_test.c` checks the rendered samples for both paths' gain inputs. A re-vendor keeps ours.
- Flash map, package identity, engine numbering and the store format are ours and are not upstream's to move
  ([11](../reson8/11-flash-layout.md), [16](../reson8/16-flash-map-inventory.md), [17](../reson8/17-packaging-record.md)).

## Round 2026-11-20

Ranges read: LOOM `b06215d..df257fe` (6 commits), fm1-base `c8e0599..7337375` (35: 25 and 10 merges),
felucca-bsp `18eadad..2a5af3d` (16: 10 and 6 merges). Owner's decision the same day: **take the fixes, skip
the features**. Every sha in the three ranges has a row of its own below (a few are repeated where the rows
refer to each other); nothing in the ranges is left untriaged.

### LOOM — 6 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `a024909` | A MIDI clock in's tempo is held steady (counted over the ticks, halved past 8 s, moved only at 0.3 %, to a tenth of a BPM); before, a steady clock read 87.9–90.2 BPM and bent the delay's echoes up to 4 semitones | **taken** | A real defect on any unit following an external clock; `app/seq/seq.c`, `seq.h`, `tests/host/seq_test.c` apply clean |
| `df257fe` | The conductor lights its root: COND's pages light the key a degree stands for, the chord now sounding, and the same note in other octaves (`seq_brain_root`) | **taken** | UI affordance on pages we keep; applies clean; host-checkable |
| `7f072d4` | `tools/demos/device_load.py` records with sox (ffmpeg's avfoundation drops or repeats frames at 512-frame buffer edges) | **taken** | Our recording path has the same tool and the same hazard; hand-merge |
| `d6a681b` | USB AUDIO's third choice (stereo: master at full level, tracks 1..8 untapped) + `audio_ahead = true` (each half rendered a block ahead, +5.8 ms, 2 KiB) for the crackle at MASTER 0 while recording | **skipped** | The stereo choice is the only part we wanted and it is not now; `audio_ahead` assumes a render may overrun a half, which `audio_ring = 2` (+11.6 ms) already covers, and its 2 KiB is RAM we just won back. Revisit if a recording run drops out or the owner wants the stereo option |
| `15d1b87` | rayon's sines folded to a quarter turn with a degree-7 polynomial (`sin_q7`) | **skipped** | rayon is subtracted here ([31](../reson8/31-engine-renumber-2026-11-17.md)); `sin_q7` would have no caller |
| `7583015` | Upstream's own base pin (`7337375`, `2a5af3d`) and `pool_spare` 2048 → 1984 | **skipped** | Our base is the fork's; the pin's content arrives through the fm1-base and BSP rows below, and we do not take a 64 B cut on LOOM's account |

### fm1-base — 35 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `397f6af` | BLE central: on a still-refused encrypted link, ask again 700 ms later, five times (a Roland FP-30X, #44) | **taken — folded** | Our fork already carries it as the cherry-pick `0f34137`; the merge takes upstream's copy and the standing open item ("drop `0f34137` when upstream lands it") closes |
| `336e462` | A SysEx stream with no put for 250 ms is let go by the main loop, not held (an FM-1 silent on MIDI until a cold boot) | **taken, inert here** | Nothing in `app/` or `base/device/` calls `plat_sysex_begin`/`put` (the backup path sends through `ota_wire_send`), so `plat_sysex_hold` has no stream to release on this build; the fix and its host test (`sysex_app`) arrive with the tree, and the first app that streams SysEx gets it |
| `140b19d` | `ble_in_time`: a time more than 500 ms from its arrival is counted late and leaves the offset alone (issue 54: one odd stamp came out 1.3 s old) | **taken** | BLE MIDI timestamps on an own-stack build |
| `68fdaf8` | With USB audio full, MASTER slides across the block instead of stepping once a block (a zipper) | **taken** | We record over USB at `usb_audio_full`; `device/uac_mix.h` only, USB tap unchanged |
| `b9890b1` | `plat_ble_rssi(link)`: a connected link's dBm | **taken, zero here** | Our own stack has no reading: `base/device/bt_own.c` returns 0 (upstream's `radio.c` implementation is the JieLi-shim branch we do not build), and nothing calls it. The API costs nothing and is there if a page wants distance |
| `4a82842` | An optional USB serial number from the chip's ID (`fm1.toml usb_serial`, `FELUCCA_USB_SERIAL_FN`) | **taken, on** | macOS's MIDI and audio setup then identify the FM-1 by the chip's ID rather than the USB port it is in, so two units swapped between cables keep their own names. +96 B flash, +32 B SRAM (`461,848` B, free SRAM 26,480 B, build `4E096C09` measured); the first flash changes the host's identity key once, so the device arrives as new and the old per-port entry is left in Audio MIDI Setup to delete |
| `21eb94d` | A build removes its package before it starts, so a failed build leaves no older package to install | **taken** | A mistyped install after a failed build is a device-run hazard |
| `04d3773` `4ae067b` `cc2fff6` `1284206` | SD card: `sd = true`, the m-card board and its files, `msc`, the start's unwind, the review fixes | **vendored, off** | `sd` stays false in `app/fm1.toml`; no flash or RAM in a build without it. Revisit only with a product reason |
| `9c77fd5` `c16f581` `c36f4ab` `6d68369` `45663f8` `909e82f` `86390aa` `7337375` | Companion: files and parameters over SysEx (cmd `0x60..0x6F`, protocol 3), a browser librarian with zip backup/restore, the template's saved settings as a file | **vendored, off** | `companion` stays false; the code compiles only with it. It is not a fix for the store's save window ([the deferral](../reson8/TODO.md)), though it is the better backup path if the owner ever wants it |
| `4cc3781` `943d22d` `f8db418` | `web/m-bootloader` 2.3 then 2.4, and the installer page's line about WIPE USER DATA | **vendored, unused** | Part of `base/web/` and its tests; we never install a bundled bootloader (`AGENTS.md`, "Installing on a unit") |
| `1e804fa` `e30f8e4` | `tools/setup_toolchain.sh` + `tools/toolchain.lock`, pinned Python (`pyproject.toml`, `uv.lock`), and `build.py`'s `.toolchain/` lookups | **vendored, unused** | RESON-8 builds from the local native LLVM and SDK assets and downloads nothing; the `build.py` toolchain patch is replayed (see "What we carry on top") |
| `4a6a0d5` | The emulator's strum plate slides over black keys too (a glissando) | **vendored, unused** | Host emulator nicety; nothing reads it here |
| `d301443` `23c6fcf` `548a2b0` `5751abb` `ca9e9a7` `941c58a` `84b3984` `dcadf8b` `eb5883e` `c115006` | The ten PR merges carrying the rows above (one of them, #61, our own "a build removes its package") | **merge** | Resolved by the rows above; the fork's own commits merge around them |

### felucca-bsp — 16 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `7cc64ce` | USB host: a bulk MIDI endpoint declaring a high-speed size (128..512) is used as 64 at full speed | **taken** | Our USB MIDI host; a controller that failed to enumerate |
| `503f509` | USB host: a 50 ms root reset, and a device that does not answer reset tried again with longer recoveries | **taken** | Same |
| `4649f1e` | `usb.c`: MIDI IN to a host that does not read is dropped, not queued (`FELUCCA_MIDI_TX_STALL_POLLS`) | **taken** | A host that stops reading must not stall the ring |
| `290da0d` | Optional USB serial number (string 3, `FELUCCA_USB_SERIAL_FN`) | **taken** | Pairs with fm1-base `4a82842` |
| `41eff43` | `ota.c`: the staging area and the update record's name per board (`OTA_AREA`, `OTA_AREA_LEN`, `OTA_REC_NAME`), `ota_record` | **taken** | The FM-1's defaults are byte-identical; the record is host-tested |
| `9c5f333` | `fm1_input`: the UI's LED levels (`fm1_led_levels_start`, `fm1_led_lv`) | **vendored, off** | No caller yet; opt-in per app |
| `db8bbc3` `025e152` `0876cfc` | A microSD card on the LCD's SPI1 (`fm1_sd_hw.h`), disk mode at the host's pace, the INDEX cache written only after its write completed | **vendored, off** | Follows fm1-base's `sd`, which stays false |
| `fbc254d` | `tools/get_sdk.sh` defaults to JieLi's Gitee mirror | **vendored, unused** | The SDK is local here |
| `2a5af3d` `078a38e` `dceb883` `94e7b28` `b44b55e` `8e2467f` | The six PR merges carrying the rows above | **merge** | Resolved by the rows above; our one local BSP commit (the soft interrupts, `chip/fm1_irq.h`) is untouched by all of them and rebases clean |

## Status of the taken work

| Item | Status |
|---|---|
| fm1-base `rated-320` merges `origin/main` (`7337375`); the fork's `0f34137` folds into `397f6af` | **landed** 2026-11-20: `0e07e56`, `RATED-320.md` records it; one implementation in the tree |
| felucca-bsp `rated-320-ring` rebased onto `2a5af3d` | **landed** 2026-11-20: `acb18b5` (the soft interrupts, the patch byte for byte), `1bf4367` (the test flake) |
| `base/` and `base/bsp/` re-vendored here at those heads, the local deltas replayed | **landed** 2026-11-20: `a09fd2e4`, 99 files; two conflicts (`unity.c`, `build.py`) |
| LOOM `a024909`, `df257fe`, `7f072d4` ported | **landed** 2026-11-20: `702e20cd`, `2ab2cec5`, `726f2329` (the last hand-merged) |
| fm1-loom's own marker (`b06215d` in `fm1-loom/RATED-320.md`) | not moved: the fork has not ported yet, and this repository's `app/` now leads it |

What the landing passed: `make build` (`C4E1901B`, image 461,352 B at the re-vendor; 461,752 B and build `47BD9F51`
with the review's fixes (`47BD9F51`, 461,752 B); free SRAM 26,512 B throughout -- `26,544` before the re-vendor, so the larger
tree cost 32 B), `make test` (host, every scenario including `seq` with the new `ext-tempo`), `make test-base`
(**95** before the review, **99** after: five BSP tests wired in, and the two new build and Bluetooth cases), `make check`, and `dsp_hash` untouched because nothing adopted
touches the DSP path. Not done, and needing its own task and a backup first: the device run (a MIDI clock in for the tempo
fix, the log's `clock boot sys 02` and rails `0B 1B now 0B 1B x0`).

**Landing notes worth keeping:**

- Two of the four base conflicts were this repository's: `device/unity.c` (upstream's `companion.c` block goes where
  it does; our `#if FM1B_RES` block stays after the backup block, which is the point of moving it) and
  `tools/build.py` (our hard stop on a missing `PI32V2_LLVM` stands; upstream's `.toolchain/` lookup is vendored
  but never reached). `device/main_fm1.c` and `host/plat_host.c` merged cleanly.
- The BSP's one local diff (the `install_fast_test` flake fix) moved into the fork as `1bf4367`, so the vendored
  `base/bsp/` is now the fork byte for byte — nothing BSP-local is left to replay.
- `base/tests/tests.mk` needs an `index`-clean `base/`: it builds its prerequisites from `git ls-files base`, so
  `make test-base` fails on a half-staged re-vendor with "No rule to make target" for the files the re-vendor
  deleted. `git add -A base` first.
- The two taken BSP fixes came with tests only felucca-bsp's own CI ran (`bsp/.github/workflows`), which is not here:
  `base/tests/run_tests.sh` now runs `bsp/tests/run_midi_tx_drop_test.sh` and `run_ota_test.sh`
  (`bsp-midi-tx-drop`, `bsp-ota`), without sanitizers (ASan hangs at start-up on this Mac).
- `git diff --check` over a committed range reports upstream's own whitespace in `base/lib/fatfs/*` (verbatim
  vendored code). `make check` checks the working tree only, so it passes; the vendored files are left as upstream
  has them rather than normalized.
- **The tests each taken commit brought, and where they run here.** Every taken item's own test came with the tree;
  the ones only a fork's or the BSP's CI ran are wired into `base/tests/run_tests.sh` now
  (`bsp-midi-tx-drop`, `bsp-ota`, `bsp-usb-host`), and the two fixes with no upstream test have one each
  (`build-stale`, and `uac_mix_test.c`'s Bluetooth-then-local case):

  | Taken | Its test, upstream | Runs here as |
  |---|---|---|
  | LOOM `a024909` | `tests/host/seq_test.c` `t_ext_tempo` | `make test` → `seq` |
  | LOOM `df257fe` | none (checked in the host and on the FM-1 by hand) | `make test` → `scenario-cond_leds` (added 2026-11-27: the degree's key bright, the same note's other octaves mid, a held chord's lowest note as the root, nothing on Steps — through the host's `expect keys`); the unit check is still owed |
  | LOOM `7f072d4` | none (a demo tool) | not automated |
  | `336e462` | `tests/sysex_app` (`tests/sysex.txt`) | `make test-base` → `sysex-app` (the feature is inert here) |
  | `140b19d` | `tests/bt/ble_time_test.c` | `bt` (`ble_time`) |
  | `397f6af` | `tests/bt/ble_central_test.c` | `bt` (`ble_central`) |
  | `68fdaf8` | `tests/uac_mix_test.c` | `uac-mix`, `uac-ring-channels` -- and the review's `bt_then_local` case, which runs `uac_bt_block` (the production helper) and mirrors the caller's two endings; the caller's own branches are checked by reading |
  | `b9890b1` | none | -- (the API answers 0 on the own stack here) |
  | `4a82842` | the BSP's `desc-serial` / `desc-serial-cdc` modes (in `290da0d`) | `bsp-usb-host` |
  | `21eb94d` | none | `build-stale` (new: a refused build removes the older package and leaves none of its own; the removal sits after the name is known, so the toml's own refusals keep it) |
  | BSP `7cc64ce`, `503f509` | `tests/usb_host_test.c` (`Digitone II's high-speed bulk 512 taken as 64`, the third root reset) | `bsp-usb-host` |
  | BSP `4649f1e` | `tests/midi_tx_drop_test.c` | `bsp-midi-tx-drop` |
  | BSP `290da0d` | `tests/run_usb_host_tests.sh`'s `desc-serial*` | `bsp-usb-host` |
  | BSP `41eff43` | `tests/ota_record_test.c` | `bsp-ota` |
  | BSP `9c5f333` | `tests/input_rate_test.c` (the LED levels) | `input-10000/5000/2000/1000` |
- **What this target reaches, of what was taken.** Live in this build: the MASTER slide (the ring's output path), the
  MIDI IN drop and the USB host's enumeration fixes (`usb_host = true`), `ble_in_time`'s guard and the central's
  late-encryption retry (the own stack), `ota_record` (byte-identical for the FM-1), the stale-package removal (a
  build step), the USB serial (`usb_serial = true` since 2026-11-20). Reached by an opt-in only: the companion
  (`companion`), the SD card (`sd`). Inert on this target: `plat_ble_rssi` (zero on the own stack) and the SysEx 250 ms release (nothing here
  opens a stream). Both arrive with the tree and cost nothing; neither is a fix this firmware can feel.
- **The re-vendor brought upstream's `pyproject.toml` with `exclude-newer = "7 days"`, which `uv` rejects as a
  relative date and then ignores (a warning on every `uv run` in `base/`). Upstream's to fix; it changes nothing
  here (`make` runs `uv run --no-project`).

## Round 2026-11-22

Ranges read: LOOM `df257fe..effdf03` (29 commits: 3 merges, 3 designs/plans only, and 23 others, two of them docs or
test-only). fm1-base and the BSP were not read this round; their markers stand at 2026-11-20. The owner's rule from the previous round applied again — **take the
fixes, skip the features** — and, on the owner's ask after the triage, `e82c9cf` (a mute as CC 9) was taken with them and
MOD VIEW (`b0e56b9`, `20ed227`) was queued rather than skipped ([the to-do](../reson8/TODO.md), Next).

### LOOM — 21 changes

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `d1de146` | A song with its loop off stops at its last bar line, not a sixteenth later (the next bar's downbeat sounded, its clock went out) | **taken** | The defect is here too: `seq.c`'s `bar_end` set `req_stop` at the bar and `seq_advance` acted on it a sixteenth late. Upstream's `stop_now` + `bar_end`'s `end` out-param ported whole; `seq_test.c`'s `t_song_end` and `songend.xy` with it |
| `80d7fca` | PRESETS steps through the scenes **in use** (Arrange, and HOME held anywhere); a turn made a copy of the scene at every empty one it passed | **taken** | A copy at each empty scene is a data-integrity bug on a page we keep: `ui.c`'s `arrange_preset` and the HOME path are the same modulo upstream fixed. `scenesknob.xy` came with it |
| `d362c83` | A held step's SEL list keeps SELECT for its rows over the lock editor, and letting go of the last held step closes it | **taken** | Both halves were missing here (`key_up` never cleared `lst.open`; the `EN_SELECT` lock-editor branch had no `!lst.open`). darosh's patch, `heldsteplist.xy` with it |
| `e166278` | NOT SAVED says why: "flash error N" (7 written but not read back, 8 the pool full, 9 a flash part not known, 10..13 the app's own) | **taken, adapted** | A failed install-run save with no reason is a device-run hazard ([fm1-loom#38](https://github.com/charlesvestal/fm1-loom/issues/38)). Adapted: `project.c` records the store's own code (`store_err`) and `ui.c` appends it when there is one; a capacity refusal keeps this tree's clearer "MEMORY FULL" (upstream numbers it 10/11). No upstream test: `storeerr.xy` written here on the host's `storefail` hook |
| `effdf03` — the ring's amount alone | The ring character's amount glides (~10 ms, `ring_glide`) and its gains ramp across the chunk, so turning it does not click; `dsp_hash` unchanged | **taken** (the glide; the dot is with MOD VIEW below) | Reproduced here first: the click measured 0.1725 against the wave's own 0.0174 step at the change (`synth_test.c`); with the glide, 0.0281. **Its engine-picker order is not taken**: this tree numbers its engines and walks the picker by number (`a6214a2d`) |
| `6623854` (+ merge `15ee184`) | A kit's pads flash and fade by time, the colour blended by what is left | **already here** | This tree has carried the fade since its own branch (`pages.c`'s `pad_lvl`, `col_mix`); only upstream's later text-colour blend differs, which is cosmetic and not worth a divergent hunk |
| `7e065fd` | Manual: recording over USB on Windows (44.1 kHz output, DirectSound) | **taken** | Doc only; `MANUAL.md`'s recording section, the stereo sentence left out (this tree has no stereo choice) |
| `e82c9cf` | A track's mute goes out as CC 9 (127 muted, 0 playing), however it changed, with CC OUT and the track's MIDI OUT on | **taken** | A feature, taken on the owner's ask: 14 lines beside `cc_out_scene`, no RAM, and a controller's mute pads following the unit is worth it. `muteout.xy` and the manual's CC OUT paragraph came with it |
| `b0e56b9` `20ed227` (+ `effdf03`'s dot glide) | **MOD VIEW**: the selected track's knobs, the filter curve and the envelope pages show what its LFOs and envelopes do, while it sounds; silent, the free-running LFO and the shared LFO still move the curve and the tick | **taken** (in `main`, `b46e451d`) | The one upstream feature this tree can carry: it rides the shared voice path, not a subtracted engine. Its design is upstream's, ported whole with the four adaptations listed below; +1,468 B of flash, 64 B of SRAM, the audio path untouched (`dsp_hash` unchanged) |
| `66a56eb` | EDIT's pages regrouped from the sound to how it plays (Engine, Sub, Play, Play 2) | **its synth half taken 2026-12-06** (landing "a track's group", below; owner) | Skipped 2026-11-24 as a UI restructure; taken now because the group's knob sits on its Play 2. Only the synth tracks' Play {mode, glide, bend, octave} and Play 2 {-, -, low cut, volume}; the rest of the regroup (Engine, Sub) stays skipped, the engine numbering permanent. MIDI keeps its old Play and Play 2 (upstream's MP override too) |
| `481c9e7` `4a71af8` `2ea25a2` (+ 3 designs/plans) | The projects on GLO's list, each slot with its tempo and scene count (store `rsv[8]`) | **taken 2026-12-18** (landing 4 of 90, below) | Skipped 2026-11-22 as a re-work on this tree's store; the owner wanted it (2026-12-18), and the tempo and count read through the container's table is the one seam the store forced |
| `84acec8` `6def9a3` `7eb5c99` `6d7203d` `b8e8db1` | The WAV export page: a backup restored into the browser build and rendered to a WAV, and reading the backup straight from the FM-1 | **skipped** | This tree has no web pages (`app/web/` is `emu/` and `words/`) and a format-v1 store the page would have to read. Revisit if an export page is wanted for its own sake |
| `b164205` `f879592` `903fa1f` | Jacquard's wavetable picture, knit's Osc 2 page, four knit presets | **n/a**, but its `pic_wave`/`wt_value` are **taken** by the 2026-11-23 round below (engine 6 `frames`) | knit, jacquard, rayon and the rest are subtracted from this tree (`dsp/synth.c`); `TP_O2WAVE` has no caller, and knit's page and presets stay n/a. The picture is what a new engine draws with, so it lands there |
| `e013bbd` (+ merge `a151acc`) | The samples page finds the FM-1 as the installer and the backup page do (HELLO on any port name) | **n/a** | The sampler is out and there is no samples page here |
| `d48d0b2` | merge | n/a | |

### What the taken work cost and passed

`make test` (host, every scenario: the 103 + `songend`, `scenesknob`, `heldsteplist`, `muteout`, `storeerr`), the DSP's
own suite (`synth` with the new ring-amount case; `dsp_hash` 392 cases, 0 differ — nothing here moves a sample), and
`make build`. Measured against `main` `a6214a2d` in a worktree: **image 471,400 -> 471,916 B (+516 B)**, RAM code
unchanged at 28,096 B, `.data+.bss` 93,332 -> 93,372 B (+40: `cc_mute_out` and `cc_mute_t`), free SRAM
26,168 -> 26,128 B (the 8 KiB reserve kept). Build `D0EAAE9F`.

One test of this tree's own came out different, on purpose: `tests/scenarios/scene_undo.xy` asserted that the PRESETS
knob **made** a scene (`769`) and that undoing it went to the scene it was made from. That is the behaviour `80d7fca`
removes, so the scenario now asserts the knob steps to the next scene in use (`257`, no stage of its own) and that the
undo behind it is the white key's. The MIDI-made scene half is unchanged.

| Taken | Its test, upstream | Runs here as |
|---|---|---|
| `d1de146` | `tests/host/seq_test.c` `t_song_end`; `tests/scenarios/songend.xy` | `seq`, `scenario-songend` |
| `80d7fca` | `tests/scenarios/scenesknob.xy` | `scenario-scenesknob` |
| `d362c83` | `tests/scenarios/heldsteplist.xy` | `scenario-heldsteplist` |
| `e82c9cf` | `tests/scenarios/muteout.xy` | `scenario-muteout` |
| `e166278` | none upstream | `tests/scenarios/storeerr.xy` (written here) |
| `effdf03`'s ring glide | none upstream (`dsp_hash` unchanged is its claim) | `tests/host/synth_test.c`, the ring amount case (written here) |
| `b0e56b9` `20ed227` (`effdf03`'s dot) | `tests/scenarios/modview.xy` | `scenario-modview`, adapted (below); `synth`'s `mod_*` cases, written here |

### MOD VIEW, ported after the round (in `main` since 2026-11-22, merge `b46e451d`)

The one change the round queued. Upstream's design is carried whole: `synth.h`'s `synth_mod_t` and `synth_mod`, written
by `synth_prepare` once a block from the newest sounding voice of the one track the UI names (`synth.c` `mod_publish`,
which the 20ed227 pass extends to the free-running and shared LFOs when no voice sounds); `pages.c`'s `mv` copy every
other frame, the knob's tick (`knob_t`'s `mod`, `knob_tick`), the Filter page's curve at the cutoff as it sounds (the
faint line stays at the knob) and the Envelope pages' bead, which glides between the drawn points (`effdf03`); Setup's
**MOD VIEW** row on `proj.rsv[3]` `MOD_VIEW_OFF`, in `project.c`'s `DEV_BITS3` so it is the FM-1's setting like CC IN;
and the guard, over 80 % of the averaged load until under 70 %. The audio path is untouched: `dsp_hash` 392 cases, 0
differ, and nothing renders differently.

What it cost, measured against `main` `a0ac786c`: **image 471,916 -> 473,384 B (+1,468 B)**, RAM code unchanged at
28,096 B, `.data+.bss` 93,372 -> 93,436 B (+64: `synth_mod` and `mv`, the two `synth_mod_t`, 32 B each), free SRAM
26,128 -> 26,064 B (the
8 KiB reserve kept). Build `D6A42986`.

Adaptations, in the round's pattern:

- **The guard reads the load through a new export.** `guard_avg_q8` is `engine.c`'s static and `eng_guard_diag[3]` is
  written only when the guard *trips*, so `eng_guard_avg_q8()` joins the other `eng_*` exports and `mod_take` compares
  it with its own 80 / 70 in Q8.
- **The wave LFO's shape is a named knob here** (`TP_LX2`, its list `VSHAPE_N`: `square` is 0, then sine, ramp, saw — the
  list follows the LFO's type, so the name resolves only once the LFO is a wave); the scenario also sets the filter type
  to `lp24`, because this tree's hybrid starts on `FT_DYNAMIC` and that page is a band picture drawn from the live
  cutoff and hi-cut knobs, which MOD VIEW does not drive: there is no response curve there to move.
- **The phases the scenario pins are made, not assumed.** A regular LFO restarts at a note, so the free-running case
  takes its phase from a note played just before the switch; the shared LFO's is taken from a transport start
  (`engine.c` restarts it there) with the track's own LFO off. Upstream's scenario assumed both were where it wanted
  them, and its free-running case failed here until the phase was made.
- This tree's power-on page (Arrange), its Setup at six turns of GLO's ring, its engine names and its own factory
  project, as in the round above.
- **Two small differences from upstream's hunk, both in the drawing.** A lock's dot is painted first and the narrower
  tick over its edge (upstream's order), so both show where they coincide. And the bead's walk stops at the curve's own
  last point: a drum kit's filter envelope is drawn as 38 points, not the melodic 46, and upstream's indices read past
  it — unreachable here today, because a kit publishes no stage (`synth_prepare` finds no synth voice on a kit's
  track), and kept from becoming a garbage draw if that ever changes.

The screen reader says nothing new (MOD VIEW shows, it does not announce), and no word needed adding (`MOD` is already
in `words.tsv` as modulation). The manual has the paragraph, Setup's list line, the tracks it follows and the averaged
load it pauses on.

Four things the port fixes rather than carrying, each found in review and each with its test:

- **The published cutoff is the voice's own.** Upstream reconstructs it: the knob, both LFOs and the filter envelope in
  one formula, which misses what the voice also applies (the performance offset, key tracking, the ~10 ms cutoff glide)
  and gets the order wrong besides — the voice clamps the knob plus the local LFO, adds the shared LFO, then the
  envelope, then limits the frequency. Measured against the rendered filter, the reconstruction read 0 where the voice
  was at 110 on a square's edge, and 102 against 117 with key tracking on. `mod_publish` now publishes `v->fco` (the
  cutoff exponent the voice made its filter from) and `v->flv * v->ffe` on top of it, in knob units: the two numbers the
  filter was built from, so a steady note agrees with the sound to the digit (`synth_test.c`'s `mod_cut_keytrack`: an
  octave of keytrack moves the curve by 14.7). Absolute, not an offset, because the page would otherwise add a snapshot
  of an offset to a *live* lock, and a lock or a motion written between two `mv` snapshots jumped the curve for a frame.
  **Its one limit is timing, and it is the main loop's:** the publication is written in `synth_prepare`, so it carries
  the last sub-block the voice rendered *before* the next stretch renders — one render interval behind the sound, which
  measured as 1.45 ms in a 64-frame repro and up to 5.8 ms at the device's 256-frame stretch. Read on a square LFO's
  edge or a filter-envelope lock's first block, the screen can be one interval behind the voice; from the next block it
  is the voice's own number. `mod_cut_order` is about the sounding voice (a shared LFO at its top holds 127, a full-down
  local LFO lifts with the envelope to 78), and `mod_silent_shared` about the silent case (the two LFOs alone).
- **A fading voice is not the new track's note — but a fading-in one is its own.** A steal configures the voice for the
  incoming track before its note starts, so upstream's `v_sounding` pick published the *outgoing* note's stage and
  level for one block; requiring a settled voice instead hid the new note through its own 15 ms fade-in.
  `steal_phase != 1` is the line (`mod_steal`, both halves).
- **A stolen note is the newest, and a reused slot holds nothing of its last note.** `voice_start` skips the age bump
  when the steal calls it mid-render, and the voice it takes is the *oldest* — so the note that just took it ranked as
  the oldest for the rest of its life, and the pick showed another voice's note instead (with key tracking, visibly:
  `mod_steal_age` reads the incoming note at 79, the two it could have shown at 64 and 66). `voice_steal` now takes an
  age of its own. And `voice_start` clears `v->fhz`, so the block a note starts on cannot publish the previous
  occupant's cutoff (the cache would otherwise answer for a filter not yet made for this note).
- **The envelope bead is kept on the curve's x range.** Upstream's walk reaches past the segment's end when a note is
  released *below* the sustain level (released during the attack), and the interpolation then extrapolates: measured
  x = −289. The fraction is clamped to 0..1 now (`modview.xy`'s early release, x = 193); the y still comes from the
  sampled level, so the bead is only as on-curve as that level is.
- **Only a synth track's pages follow**, a kit's and a MIDI track's don't: a shared pan LFO routed to a MIDI track was
  drawing a tick on Mix although the MIDI path applies nothing, and a shared cutoff route drew one on a kit's bus
  filter, which `glfo_kits()` moves on the keys instead (the design excludes those pages anyway). `expect modview`
  reports that same eligibility, and `modcut` / `envdot` are −1 on every frame that draws no such curve or dot: the
  band picture (whose low edge is the live cutoff knob, not a curve at it), a kit's own filter page and its bus filter
  off. The guard compares the average in Q8, too: in whole percent 80.x % read 80 and the guard never tripped there
  (`modview.xy` pins its two lines, 80 keeping it on and 70 keeping it off; the host's `load` is whole percent, so the
  fractional 80.x % case that the Q8 comparison is for is not in the scenario).

**Adaptations, for the next one of these:**

- This tree powers on to Arrange (`ui.c`'s `ui.page = P_ARRANGE`), so `scenesknob.xy`'s opening `tap HOME` is dropped:
  HOME from Arrange goes to Song. Upstream boots elsewhere.
- The GLO page ring is Mix, Tempo, EQ, color, out, LFO, Setup, Debug here, so `muteout.xy` steps **6** to Setup, not 5.
- The ring's implementation is not upstream's: it is a modulation-index blend (`char_coefs`' `(1-a)m` / `a m`), not
  two crossfaded gains. The click is the same defect and the glide the same fix, but the hunk is a per-sample
  `r0 + dr0` / `r1 + dr1` in `char_loop`, and `cz[6]` (the sampler's, unused by the ring and zeroed on a type
  change) is the run flag.
- Upstream's own tests assume upstream's page order, its factory project and its boot page; every one of the six
  needed at least one line of that adapted here, and the two without a test needed one written against this tree's
  own hooks (`storefail`, the DSP harness).
- `e166278`'s codes, adapted: `store_err` is the store's own return (`save_buf`, so 7/8/9), `-13` held by a backup and
  `-12` the settings that do not pack; a capacity refusal keeps this tree's "MEMORY FULL" rather than upstream's
  10/11. The screen reader's example message (`ui.c` `speak_dump`) took upstream's "flash error 7".
- **Two inherited behaviours worth knowing** (upstream's, not introduced here):
  - `key_up`'s new `lst.open = 0` cannot tell a held step's list from the Steps page's pattern list, so tapping a step
    key closes the latter too. No scenario depends on the old behaviour; changing it would be this tree's own fix,
    with its own test.
  - A **stolen** ring voice takes its first chunk's depth from the faded-out note's: `voice_subblock` calls
    `voice_steal` (which configures through `char_prep`) and clears `cz[]` — the glide's run flag among it — after
    (`dsp/synth.c` `voice_subblock`). The new note then glides from the old amount over ~10 ms instead of starting at
    its own: not a click, but not "a new note starts where it is" either. Left as upstream has it (no test here pins
    the difference, and moving the clear above the configure is a divergence of its own); recorded so the next round
    or the owner can call it.
- **The ring: the glide only, not upstream's gain ramp.** `ring_glide` saves the previous gains in `cx[4]`/`cx[6]` so
  `char_loop` can ramp across the chunk, but `char_coefs` — which runs in the same call — writes both to the new gains,
  so the ramp's slopes are always 0 and it can never run (upstream's as well). Measured: the ring case renders
  0.0280699 with the ramp and 0.0280699 without it, and `dsp_hash` is unchanged either way; the glide alone is what
  takes the click out. The ramp and its two coefficient slots are left out here, and a comment says why.
- **This tree's own fix on top of `e82c9cf`: the mute's echo.** A mute's CC 9 goes out absolute (127 / 0), but with
  Setup's CC IN **endless** an incoming 127 reads as −1: a controller or DAW that mirrors MIDI OUT would send the mute
  straight back as the turn that undoes it (`muteout.xy`'s endless case failed exactly so before the guard). The port
  keeps the value that actually went out for each track (`cc_mute_out`, set only when `cc_send` sent it, so CC OUT off
  or a track's MIDI OUT off keeps none) with its time, and swallows one CC 9 in that matches it within
  `CC_MUTE_ECHO_MS` (300 ms). Upstream has no guard; this is the one place the port goes past it, with the scenario to
  hold it, and the window is what keeps it honest: a value that went out and was never echoed cannot swallow a hand's
  turn later (`muteout.xy` fails that case with the window removed, checked). **The residual, stated:** in endless mode
  an identical value arriving within those 300 ms of our own send is indistinguishable from the echo and is eaten —
  one turn lost, never a loop. Upstream's whole behaviour is worse (`muteout.xy`'s echo case re-mutes: `ccouts 2`).
- **Checked and not a problem: a mute sent during a streaming backup.** `bu_hold` does not stop `ui_frame`, so a mute
  can change mid-backup, but the BSP serializes: `ep1_tx` sends the SysEx ring first and notes only `while (!sx_busy &&
  so_r == so_w)` (`base/bsp/chip/usb.c`), so the CC waits for the stream's end (`midi_out_q` bounds the wait; past it
  the CC is dropped, not interleaved). No corruption, and the drop is one missed pad update.

## Round 2026-11-23: `frames`, engine 6 — our fork's engine, upstream's picture

Not a sync round and not a re-vendor: the one port this landing took, from two trees at two heads, neither of them
`origin/main`'s tip. Design the landing's design, plan
its plan, record
[the landing](../reson8/43-frames-engine-landing-2026-11-23.md). Why an engine is taken at all after the
assessment's "port none": [the to-do](../reson8/TODO.md) and [the roadmap](../reson8/ROADMAP.md) carry it as a
**Frames-only** exception, with these two documents as its design.

| Source | Head | What was read, and taken |
|---|---|---|
| our LOOM fork, `fm1-loom` branch `rated-320` | **`83f206e`** — the fork's `rated-320` tip that day, not an upstream commit | `app/dsp/synth.c`'s `wt_prep` (`:453`), `wt_chunk` (`:478`), `wt_run` (`:524`) and the `EG_JACQUARD` branch of `voice_chunk` (`:2956-2966`, the scan envelope's coefficients); the note path its state needs — `eng_init` (`:391-416`), `voice_start` (`:1567-1590`), `voice_steal` (`:3027-3040`), the mono branch (`:1949-1956`); `tools/gen_wavetables.py`; `app/pages.c:4710` `draw_jacq_env`; `tools/presets/jacquard.py` (its first eleven at the landing, all 29 after the same day's preset pass) |
| upstream LOOM, `fm1-loom` `origin/main` | **`b164205`** — an ancestor of `origin/main` (`effdf03` that day), inside the 2026-11-22 round's range | `app/pages.c:3910-3937` `pic_wave`; `app/dsp/synth.c:447-458` `wt_value` |

Upstream has no scan envelope, no level machinery and no `draw_jacq_env`, so the engine's *sound* has no upstream head
to be said to come from; the fork's tip is where the sound is. The picture has no fork copy (`b164205` is upstream's),
and the 2026-11-22 round could only mark it **n/a** because jacquard was subtracted here — that row now reads *taken
for the picture*, and nothing else of `b164205` is (its knit changes have no engine here).

**Neither marker moves.** The LOOM row's *Ported to* still names what a round compared and ported; this is a fork's
engine plus one commit's drawing that was already inside the marked range, and `83f206e` is reachable only through the
fork (`fm1-loom/RATED-320.md`). A later round reads `b164205` as done for the picture, and looks for the engine in the
fork.

### Path mappings

| Source | Here |
|---|---|
| fork `app/dsp/synth.c` `wt_prep` / `wt_chunk` / `wt_run`, whole | `app/dsp/frames.h` as `wt_prep` / `wt_chunk` / `wt_run` (`static inline`, the `lofi.h` pattern), taking the values they read as arguments |
| fork `voice_chunk`'s `EG_JACQUARD` branch (`:2956-2966`) | `app/dsp/frames.h` `wt_sub` (the same branch, lifted whole) |
| fork `eng_init` / `voice_start` / `voice_steal`'s frames arms and the mono branch | `app/dsp/synth.c` `wt_sync` plus the `EG_FRAMES` arms of `eng_init`'s note cases, `voice_start` and `voice_steal` |
| fork `tools/gen_wavetables.py` | `tools/gen_wavetables.py`, `build/gen/wavetables.h` (16 frames × 256 int8 × 9 tables, 36,864 B) |
| fork `app/pages.c` `draw_jacq_env` | `app/pages.c` `draw_frames_env`, drawn by `draw_sub` on `P_SUB` |
| upstream `app/pages.c` `pic_wave`, `app/dsp/synth.c` `wt_value` | `app/pages.c` `pic_wave`; `app/dsp/synth.c` `wt_value` (the one helper the fork has no copy of) |
| fork `tools/presets/jacquard.py`, its first eleven at the landing and its 29 after the same day's pass | `tools/presets/frames.py`, through `tools/presets/lib.py`'s recipe form |
| the fork's own gate (`tests/host/wt_test.c`) | `tests/host/frames_ref/` (the fork's bodies **and** its Sub-page branch frozen at `83f206e`, 24 kernel cases and 5 lifetime sequences, byte-goldens), `tests/host/frames_match.c` (this tree's kernel against them) |

### What was adapted, and why

The kernel's four adaptations are the file's own header comment (`app/dsp/frames.h`), and they are exhaustive so a diff
against the fork reads:

1. **The state is a voice's block.** Every `v->o[k]` is `z->o[k]` of a `wt_t` (13 floats) in `vx[NVOICE][VOICE_EXTRA]` —
   `voice_t.o[0..3]` are the hybrid's pending-note bookkeeping here, and every voice engine here keeps its per-sample
   state in that block (`wt_sync` on `osc_sync`, beside `pm_sync` and `pulse_sync`). Joining `eg_meng` is what makes the
   wrapper lawful, and it brings the look-ahead, which the fork gives jacquard too.
2. `v->c.ex[]` is an `ex` argument, and `v->c.e[]` / `c->ek[]` / `c->freq` are `e` / `ek` / `hz` — the caller's, as
   `voice_chunk` has them. The per-chunk coefficients stay in `cfg_t.ex[0..14]`, the fork's layout unchanged.
3. `c->stereo = 0` and `wt_run`'s `xr` are dropped: this tree's `cfg_t` has no stereo field and its voices are mono
   (the fork's own `wt_run` already did `(void)xr`).
4. The fork's two private helpers are `wt_step1` / `wt_wrap1`: `synth.c`, which includes this header, already defines
   `wrap1`.

Beyond the kernel:

- **`ex[]`'s blanket copy is switched off for this engine.** `voice_chunk` copies the eight knob bytes into `ex[0..7]`
  for every meng engine, but this engine's `ex[0..9]` are *derived* by `wt_prep` (rate, table, frame and blend, warp,
  ripple's rate and depth, the level pair); the knobs reach it through `e[]`/`ek[]`, as the fork has them.
- **The picture's scan comes from a published tuple.** Upstream's `pic_wave` reads `par[]`; here the bright frame must
  follow the *voice*, so `mod_publish` (the MOD VIEW seam, whose design is upstream's `b0e56b9`/`20ed227`) publishes a
  five-value tuple — table, scan (normalised from the fork's `o[9]` in frames to 0..1, which is upstream's scale), warp,
  ripple depth and rate — under a **sequence number** the writer bumps odd → writes → even and the reader re-reads once,
  and only from a voice that is this engine's and already configured (`meng_was[vi] == EG_FRAMES`). `bend` and `ripple`
  are the voice's own prepared `ex[4]` / `ex[6]` / `ex[5]/ex[0]`, not a second derivation, so the picture cannot disagree
  with the sound in the low bits. `wt_value` is the read, level-aware, so enabling the five levels later does not break
  the drawing; this landing draws level 0 and says so.
- **`WT_FRAMES` / `WT_TABLES` are `WT_NFRAME` / `WT_NTABLE`'s aliases** (`synth.h`): the picture needs the counts, and the
  table header is `synth.c`'s alone to include (`WT` is one external definition). `_Static_assert`s in `synth.c` bind
  the aliases to the header's numbers.
- **The bench reply's name has its own length.** `BENCH_NAME` 40 in `app/samples.c`: `NAME_LEN` 12 was the voice
  name's limit, and the frames rows are named `frames still` and `frames scan+ripple at the note's rate` — a device row
  the reader can match. The part's length is asserted against `rp.b`'s 320 B.
- **`XY_VPROF` is not built**: part 7 has been over its capacity since lofi landed (`60 > 57` at six engines), so the
  per-engine cost is read from part 1. Its repair is its own item ([the to-do](../reson8/TODO.md)).

### What was not taken

- **The fork's eighteen further presets** (six from `2c589b9`, twelve scan-envelope patches from `368e534`) — tuned on
  LOOM's tree and left as candidates at the landing, then **shipped in the same day's preset pass** (all 29 of the
  fork's, factory 66). The pass is what changed the decision: the landing had not gated their levels on this tree, and
  the pass did ([record](../reson8/43-frames-engine-landing-2026-11-23.md) §9).
- **The five pitch levels** (`WT_NLEVEL` stays 1, as the fork ships it; the machinery compiles and the picture reads
  level 0). Five levels would be 71,424 B of tables — +34,560 B over one — a recorded lever, not this change.
- **The fork's extra engines and upstream's picture arms for engines we do not have**: nothing else of either tree.
- **The name jacquard and the weave vocabulary** (`AGENTS.md`): the engine is `frames`.

Both taken sources are MPL-2.0 and stay MPL-2.0.

The reference tags stay at the import; a round that lands records its heads here rather than adding tags, because
the ported upstream shas are in the fork repositories and reachable only through them.

## Round 2026-11-24: the three upstreams, straight into this tree

Ranges read: LOOM `effdf03..22d9613` (3 commits), fm1-base `7337375..2bb8e74` (84: 64 and 20 merges), felucca-bsp
`2a5af3d..2bd9dbe` (21: 14 and 7 merges). Owner's direction the same day: **sync into RESON-8, not into the fork
clones** — `base/` and `base/bsp/` are merged here and `fm1-base`, `fm1-base/bsp` and `fm1-loom` were read only. The
standing rule applied again: **take the fixes; a feature arrives vendored and off**, each with a revisit condition.

How a component arrived: a three-commit scratch repository — the last upstream commit both trees share (`7337375`,
`2a5af3d`) as the base, this tree's vendored copy as ours, the new upstream head as theirs — merged, the conflicts
resolved by hand, the result copied in. (Merging against the *fork's* head instead puts the fork's own changes in the
base, where upstream's copy of them silently wins: the first attempt did exactly that and was thrown away.)

Conflicts, 11 in `base/` and 1 in `base/bsp/`:

| File | Theirs | What the merge keeps here |
|---|---|---|
| `bt/br/bt_acl.c` | the render-jobs pipeline (`ba_pcm_acc`, `ba_keep_add`, `ba_sbc_out`) | this fork's handoff block (`bt_handoff.h`) and its scheduling; `ba_emit` renamed `ba_sbc_out` so `bt_keep.c`'s contract holds; a comment records that `bt_audio_jobs` is **not** wired into the handoff path |
| `bt/br/bt_handoff.h` | — | `pcm[]` is `aligned(4)` now: `sbc_pcm_zero` reads a frame as words (upstream's `ba_pcm_acc` had the same attribute for the same reason) |
| `device/main_fm1.c` | `fm1_clock_restore` under `irq_save` | the `FM1B_CPU_396` guard (a firmware here never sets the clock), with their `irq_save` inside it |
| `device/storage.c` | `APP_STORE_BOUNCE`/`ST_BOUNCED`, `st_crc_add` | `st_crc_run`+`st_crc32` (one step function; `st_crc_add` an alias), `plat_store_buf`, `st_check` (`st_body`'s alias when bounced) |
| `device/unity.c` | the companion block's close | the `res.c` include at the end of the device includes, where the region change put it (now after the companion's `#endif`) |
| `include/plat.h` | drops `plat_bta_encode` | our `plat_bta_encode` (the fork's handoff) |
| `tests/bt/run.sh` | `bt_keep` | both tests |
| `tests/stack_depth_test.py` | a word-table case | both cases |
| `tools/build.py` | `isolated()`, `tc(cwd=)`, `conf_gen`, `app_end`'s XIP, `sizes.json` | the native-LLVM path first (`llvm_toolchain()`, LLVM names, `-S` without `-c`, `llvm_disassembly`), inside their `cwd=` convention; their other additions kept |
| `tools/fm1pkg_make.py` | `app_end`'s slot | this tree's flash map (`0x97000` pool, `0xDE000` BTIF) |
| `tools/stack_depth.py` | `hist`, the word tables | the mask-bounded tables |
| `uv.lock` | the current lock | theirs whole |
| `base/bsp/tests/install_fast_test.py` | `f9f0609` (read after `dev.wait()`) | theirs; the fork's `1bf4367` is retired (same intent, simpler) |

Four fixes after the merge, all of them ours: `bt/br/bt_sbc.c` declares `memcpy` (the silence frame uses it and the
firmware unit has no libc), `device/storage.c`'s save loop balanced (`#endif`), `base/tests/storage_pool_test.c`'s
`plat_store_buf` case is `#if !APP_STORE_BOUNCE` (a bounced store has no payload buffer), and `host/plat_host.c`
skips the boot's `app_splash()` for an app with `APP_SPLASH_FRAMES` (below).

### LOOM — 3 changes

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `7422d09` | MOD VIEW's dot crosses the sustain: a held note's bead moves along the sustain line over 7 s and waits at the release's start; the character's coefficients call one copy of `exp2`/`exp` (`ch_exp2`, `ch_exp`, noinline): the image 3.4 KB smaller | **taken** | MOD VIEW is ported here; `dsp_hash` 469 cases, 0 differ (the change is codegen); ported by hand (our fork's ring glide makes the `CT_RING` hunk differ), `modview.xy` extended |
| `7f774c4` | knit's Engine and Osc 2 pages share one picture | **n/a** | knit is subtracted here (`app/pages.c` has no `pic_knit`/`draw_knit_o2`) |
| `22d9613` | the emulator gets Save backup / Load backup (`fm1.toml emu = ["backup"]`) | **skipped** | the base part is already vendored (`base/web/emu/parts/backup.js`), but `build.py` gates emulator parts on the app's own page loading `app_worklet.js` and our `app/web/emu/` does not: the key alone adds nothing. Revisit if the browser emulator should carry the backup (the page then needs the worklet) |

### fm1-base — 84 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `58ea7e4` | `app.h`'s store places checked against the data area above the app area (a probe compiled to IR, the build stops) | **taken, live** | every build now runs `store_errors()`; this tree's map passes (`project.c`'s map, pool and `APP_RES_BASE` are inside `STORE_GLOB`'s regions) |
| `fd37fa9` | `boot_rc_bit` out of line: the boot decoder 2,022 → 1,144 B | **taken, live** | `boot_pack = true` here: **−878 B** for a call a decoded bit, at boot only |
| `7601845` | a frame of silence after silence is the kept frame's bytes (bit for bit) | **taken, live** | pays on every idle stream; our `bt_sbc.c` is fork-modified (`SBC_HOT`, `sbc_ram`) and merged by hand; the `memcpy` declaration above |
| `ddd79a8` | the BR/EDR signalling goes into the TX buffers from IRQ 40 (`bt_ltx.c`) | **taken, live** | this unit renders 48–58 % of the frame with the main loop held: exactly the lost-switch failure it fixes |
| `86bb04d` | BLE: encrypted 250/251-octet PDUs, a zero-length group response, the discovery timeout (issue #37) | **taken, live** | the fork carried the same fix as `2e316ac`; upstream's copy (and its tests) replaces it, and the merge's one duplicate struct member was removed from `tests/bt/ble_central_test.c` |
| `3f9270a` | no Bluetooth MIDI port in the shared port lists (an install or a backup is not offered over one) | **taken, live** | the defect was live here: `base/tools/fm1ports.py` matched our unit's "… Bluetooth" port and `fm1_backup.py`/`fm1_install.py` pick through it; `web/fm1ota.js` had the filter, the Python tools did not |
| `1f97ca5` | `fm1ota.js`: a device back from an update that answers only `NAME_`+3 digits is asked again for its whole identity (`settle`, up to 10 s; `sameId`) | **taken, live** | the first boot after an install here sets up the store and pool — the slow decode this reports on |
| `9ea08b3` | `OUT/sizes.json` for every build; the IR pass no longer passes `-c` with `-S` | **taken, live** | our `ir_pass` is exactly the `-S` path (`app/build/sizes.json` is written) |
| `2c20ff2` | `tools/ramcode.py`: a switch's table is data; a direct call between RAM code and XIP refused | **taken, live** | the build links and passes with it; no `ram_code_allow` here to be caught out |
| `1cfaa04` | `tools/stack_depth.py`: a table of words is data; the USB host's probe a built-in bounded recursion | **taken, live** | removes the workaround this tree carried in `fm1.toml` `stack_bounds` (the three entries still agree with the built-in table) |
| `f70687f` | the radio shim's delays only where JieLi's shim is linked: 150 B of RAM | **taken, live** | `ble_stack = "own"` here: the guard fires |
| `df754d8` | host simulator: `splash_lit`, no SysEx without a computer or a USB host | **taken, adapted** | the boot splash is not drawn for an app with `APP_SPLASH_FRAMES` (below) |
| `59664ea` | host simulator: the USB serial console in a script (`console`, `expect_console`) | **taken** | harness only |
| `ececeec` `b0c4ead` | `APP_UPDATE_BEGIN`: an update or the soft key's UBOOT asks the app to stop first (300 ms at most) | **vendored, off** | the hook is not defined here; without it `update_ready()` is 1 and the image unchanged. Revisit if an install should stop the sequencer and let MIDI OUT's held notes go |
| `03fe71b` `17cac74` `e2576fd` `2bb8e74` | `fm1.toml app_end`/`app_clear_end` (a bigger app slot), the loader's slot switch and check, sizes.json's slot, the README | **vendored, off** | the flash map is ours (`docs/reson8/11-flash-layout.md`: a bigger slot is deferred until the linked size needs it); defaults move nothing, and `e2576fd`'s loader check only bites with `app_end`. **Revisited 2026-12-01: the slot is taken, our way** (`app_end = 0x97000`, no `app_clear_end`: that range is our store pool; `38db9343`, the slot's design) — the linked size needed it (300 B spare, the keys on time next) |
| `bfafc67` | saves need not silence the sound: erases in ~1 ms windows (`FM1B_ERASE_SLICED`) | **on in RESON-8 since the owner's 2026-12-05 decision** (branch `erase-sliced`, unit test pending) | a save here is `audio_silence()` + a 4 KiB erase per object. The gesture it would cover is narrower than it looks: `autosave()` refuses while playing, recording or anything sounds (`app/ui.c`), so the common save cuts nothing; a manual SAVE mid-playback is allowed and erases about seven sectors for a full project, each 8–17 ms silenced (~60–120 ms, a flicker). Measured on `erase-sliced` against main `c38225b9`: **+1,364 B image, +1,616 B RAM code**, free SRAM 42,248 → 40,600 B (the define in `app/app.h` moves the build id: `F832CDB0`). **Owner, 2026-11-24: not yet** (upstream's `docs/EXPERIMENTAL.md` had never run it on a device; the P25Q80H's suspend is not established on an FM-1); **2026-12-05: on**, with the readout (`app_log`'s `erase` lines) and the two BSP fixes below. The item, with the first bench test, is [the to-do](../reson8/TODO.md)'s |
| `c1c3bb3` `31e4587` | `APP_STORE_BOUNCE`: the store's RAM one 256-byte page (3,584 B less), its readers paged | **n/a** | refused with `backup = true` (`storage.c`'s own `#error`), which this tree builds |
| `56b4416` | the boot decoder's pool clear covers its tables | **vendored, inert** | the premise cannot hold: the pool is 327,536 B against 8,270 B of tables, and `main_fm1.c` already asserts it |
| `bca6c41` `1baa772` `0095d1c` | Bluetooth audio: the stream's SBC frames as the app's render jobs (`bt_audio_jobs`, `bt_keep.c`) | **vendored, off** | this fork hands the whole block to whichever core is free; the job path would need that handoff taught to keep frames (comment in `bt_acl.c`). Off by default and nothing calls `plat_bta_job*` here |
| `20df66d` | every name the FM-1 shows is `FM1-XXXX` (`usb_name_fn`, `plat_dev_id`, `ble_name_is_fm1`) | **vendored, off** | the app sets none of them; this unit stays `FM-1_1000` / `RESON-8 FM-1`. Revisit if the naming should move |
| `134cb21` | `plat_midi_rt` and `APP_TICK_FAST` (10 kHz): CLOCK OUT's ticks straight into the endpoint | **vendored, off** | needs an app tick (`app_tick_fast`) this tree does not define; the BSP side (`usb_midi_rt`) arrived this round, so it is now one app hook away. Revisit if external gear complains about our clock (418 µs sd → ~0) |
| `dbecd83` | `plat_boot_read`: the boot area as stored, read only | **vendored, inert** | no caller here |
| `0279273` | `plat_battery_charging`: 5 V, the charger, charge full | **vendored, off** | behind `APP_BATTERY_RAW`, which is not defined; upstream has not measured it on an FM-1 |
| `38a2052` | `conf_gen`: an app script's stdout sets `fm1.toml` lines | **vendored, inert** | no `conf_gen` key here |
| `61ab59e` | the pages' fonts bundled: no page asks an outside host | **vendored; our page bundled too 2026-11-27** | the backup page it fixes is built from `base/web/`. Our emulator page (`app/web/emu/index.html`) links `../fonts/fonts.css` now, which the build fills from `base/web/fonts/` (the copy this commit added to `build_web`), so no page of ours asks `fonts.googleapis.com`; `tests/host/outside_hosts_test.py` keeps it so |
| `82c2ef0` | USB audio options: host clock, 24-bit, capture, async output, split, names, lent rings (each off) | **vendored, all off** | nothing enabled; this tree records over `usb_audio_in` at 10 channels and its own scenario (`usbtracks.xy`) still passes |
| `6dbcce9` `07a3fc7` `d7a61c7` `dd0b5cc` `110ae35` `3bd9af4` `e0940c3` `8b5c56d` | SD card: streams for an app, read-ahead, two clock opt-ins, FatFs `f_expand`/`f_unlink_entry`, the watchdog, the host's `sd_*` expects | **vendored, off** | `sd` absent here; revisit with a product reason for a card (then take `dd0b5cc` and `110ae35` with it) |
| `7034bff` `33a6c6e` `8331c61` `9ae86ff` `40c28de` | live mirror: the LCD's byte order, an events mode (v5), the pump, its test | **vendored, off** | no mirror app here |
| `961819c` `e7abeab` `345c62f` `28c091d` `9476e47` `4e9e571` `039eb4d` `7f6556f` `bbe9ce6` `850b37e` `036c543` `d033fb5c` | the toolchain container pinned and hardened, Docker-or-podman, the CI workflows, osv/zizmor | **vendored, unused** | this tree builds with the native pi32v2 LLVM, no Docker; the `tools/build.py` deltas are replayed around them |
| `d33fb5c` `f67e481` `2ebd5fd` `e7ea756` `474e0df` `7932dff` `b41b6f7` `128f446` `b0c384b` `b4bdfc4` `68a988b` `3194f22` `98088bb` `46c55d0` `f7a0106` `565fafe` `988b1f0` `5d13116` `6fe49ea` `5c82172` | dependency bumps (`uv.lock`), the Dependabot workflows, and the twenty merges carrying the rows above | **merge** | resolved by the rows above; `uv.lock` is upstream's whole |

### felucca-bsp — 21 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `7f86288` | a host that does not read: SysEx answers are kept and the MIDI IN FIFO is not flushed (only notes/clock/mirror frames drop) | **taken, live** | this tree both sends clock and answers over USB (`ota_wire_send`, `backup = true`): the exact failure it fixes (13 of 71 editor INFOs lost before, 0 of 70 after) |
| `3c80360` | `ep0_service`: a SETUP that came before SentStall was serviced is answered in the same pass | **taken, live** | macOS enumeration stalls |
| `dfa1648` | `fm1_perf.h`: DBG_CON's bits 0–2 start the cycle counter too, behind the debug unlock | **taken, live** | the benches here read the cycle counter; the alternative is a silent TIMER4 fallback |
| `2600dc6` | `fm1_rescue`: a flash head whose `isd_config.ini` another tool rewrote still reads as V15's or V16's | **taken** | tooling; relevant when installing over a foreign image |
| `e2e0f5e` | hwtest takes the UC25HQ80's id as well as the Puya P25Q80's | **taken** | a comment in `chip/fm1_flash.h` plus the example; no gate in the library compares the id |
| `f9f0609` | `install_fast_test.py`: read the flash after the loader has exited | **taken** | the fork's `1bf4367` fixed the same flake; upstream's text replaces it |
| `13e4c44` `03ba4de` | the loader's bigger app area (`FL_APP_END`, `LDR_SLOT_SWITCH`, `RAMFN_LDR`), and its bounds test | **vendored, defaults** | all defaults leave this tree's map as it was (`FL_APP_END` 0x93000, `FL_DATA_LO` 0x97000); `RAMFN_LDR` keeps loader-only RAM code out of apps |
| `ab94f92` | a 4 KiB sector erase in ~1 ms windows (`FL_ERASE_SLICED`) | **on in RESON-8 since the owner's 2026-12-05 decision** (branch `erase-sliced`; the web build needs no `=0`: host and web never compile `base/device`) | the enabling code for `bfafc67` (that row has the decision and the measurements); off by default, and upstream's `docs/EXPERIMENTAL.md` says never on a device yet |
| `f4692d7` | real-time MIDI from the 0.1 ms tick (`usb_midi_rt`) | **vendored, off** | `FELUCCA_MIDI_RT`; pairs with fm1-base's `APP_TICK_FAST`, which this tree does not define |
| `82c2ef0` | the USB audio options (host clock, 24-bit, capture, async, split, names) | **vendored, all off** | see the fm1-base row |
| `f869dfa` | `usb_mirror_pump`: the mirror's packets from the main loop | **vendored, off** | no mirror app here |
| `5c1b3a3` `c76eb34` | SD: a DMA receive ending in SPI1's interrupt, SCK driven hard | **vendored, inert** | the ISR entry is weak and `sd` is absent |
| `2bd9dbe` `a858fee` `bf6ab2f` `7b77bfb` `4dbc531` `787a042` `cfaa97f` | the seven merges carrying the rows above | **merge** | resolved by the rows above; our soft-interrupt commit did not collide with any of them |

### What the round cost and passed

`./build.sh`: **image 512,180 B** (was 517,204) — **−5,024 B** — free SRAM **27,504 B** (was 25,856) — **+1,648 B** —
RAM code 26,156 B, `.data+.bss` 93,940 B, pool 327,536 B; the loader 14,912 B, `ota.bin` 12,818 B; build `4FF2D249`.
(The LOOM port is 3,116 B of that cut, the boot decoder 878 B, and the rest the base's own code changes.)
`dsp_hash`: 469 cases, 0 differ or gone, 0 new (the LOOM port is codegen only). `make test`: every unit, the platform
and every scenario (`modview` adapted, below). `make test-base`: the platform's suite, which the round also fixed:
`storage-pool-bounce` (`plat_store_buf`'s case under `APP_STORE_BOUNCE`), `bt` (the duplicate struct member) and the
bounced storage build (`st_check`'s alias).

### The host's boot splash

Upstream's `df754d8` calls `app_splash()` in the simulated boot, for `splash_lit`/`splashshot`. Our app animates its
splash from the main loop and its frames swallow input for 1.2 s, so every script would start mid-splash (the layout
sweep's first spin, at 300 ms, was lost). The host draws the boot splash only for an app without
`APP_SPLASH_FRAMES`; this app's splash has its own scenario (`tests/scenarios/splash.xy`, `splash SEED`).

### Open questions this round raised

- ~~A hybrid voice held past ~10 s ends on its own~~ — **answered 2026-11-27: the instrument's own decay, not a
  fault.** The dot is the shared envelope's stage and level (`synth_mod`'s `ast`/`alv`, the Envelope page's picture),
  but the voice's *end* is the hybrid engine's: `hyb_seg` returns 0 and `eng_run` sets `ENV_OFF` when
  `lvl × damp < HYB_END` (`app/dsp/hybrid.c`), −67 dBFS of the partials' summed level — about −70 dBFS of the
  engine's output, before the mix's own gains. `damp` is a rate, not a time: the damper takes 100 dB/s at MIDI 24 up
  to 150 above C2, ×(127 − E4)/63, so the ride down to that floor lasts `(lvl + 67 dB)/rate` — shorter the quieter the
  note already is. A struck note's partials decay as it is held, so a long hold leaves a low level at the note off.
  The shared amp envelope's own release is untouched and is what the dot would follow: at r 90 it runs ~0.9 s.

  **The figures, with their settings** (host: the default hybrid instrument, identity 1, a struck model; the amp
  envelope a 0, d 0, s 127, r 90; the hybrid's **E4 — the damper — at its default 64**, so the rate is σ(note)
  alone, 150 dB/s at C4; `envdot` read every 20 ms). The dot's last frame after the note off, by hold: **1 s
  360→380 ms (present at 360, gone at 380), 3 s 300→320, 7 s 200→220, 10 s 120→140, 13 s 40→60.** At that rate the
  lengths imply the partials' summed level at the note off fell from ≈ −11 dB (1 s) to ≈ −59 dB (13 s), about
  4 dB/s — and the run's own output RMS fell 4.3 dB/s, the same slope, so the two readings agree. Velocity moves it
  a little (a 1 s hold: 380 ms at velocity 127, 300 at 20), so the level is not wholly normalised per note; the
  account does not change. The same 3 s and 13 s holds on a **held** instrument (E1 3, the flute set) both end at
  **460 ms**: its level does not decay, so the release does not shrink. With the damper off (**E4 127**, `dstep` 1,
  the engine's floor never reached) both holds end at **940 ms** instead: that is the shared amp envelope's own
  release (r 90: 0.68 s to 0.1 %, ~0.91 s to `ENV_OFF`), which can be the bound only when the damper is not — and
  not always even then: a struck note's own decay crosses `HYB_END` during a long hold with the damper off too (the
  piano's dot went during a 30 s hold at E4 127), and a short amp release (a low r) ends the voice before either. The
  figures above are the settings they name; nothing here is a rule about every patch.

  So it is the level, not the hold, and not a voice steal, an idle timeout or the tail pool. Nothing to fix: the
  voice ends at −67 dBFS of the partials, and a damper that ends sooner on a note already quiet is what a dB/s
  damper does. Whether that last 40 ms is *audible* was not measured — the floor is −67 dBFS before the mix's gains,
  which makes it unlikely, but this is a host reading, not an ear. (`modview.xy` checks the release dot on the fresh
  note after its long note, so the check does not depend on the instrument's decay; its own long-note check waits
  400 ms before demanding no dot, well past the 140 ms measured at a 10 s hold.) The round's first probe (the
  `modview` session, read at 40/80/160/240 ms) saw the same shape; this finer one is the record. Host figures
  throughout; no unit was played for them.
- ~~`bt_audio_jobs` arrives off and is not wired into the fork's handoff~~ — **recorded as not wanted (owner,
  2026-11-28), and the build now refuses it.** The flag turns on `BA_KEEP`/`bt/br/bt_keep.c` (`base/device/bt_own_audio.c`
  under `FM1B_BTA_JOBS`, 1,280 B of the pool) and `plat_bta_job*`: the feed keeps each completed SBC frame's PCM and the
  app's render job encodes it on either core. Its purpose is to move the SBC encoding off the first core's post-render
  path — which `bt/br/bt_handoff.h` already does at block granularity (rated-320, 2026-11-04, running ever since; the
  app calls `plat_bta_encode()`, `app/engine.c`). Two reasons it stays off, both checked in the tree, not assumed:
  **nothing would happen if it were set** (`bt_audio_feed` has no `ba_keep_add`, so the ring stays empty, and nothing in
  the app calls `plat_bta_job`), and **wiring it would buy neither the CPU** (already off the first core) **nor
  latency** (upstream's keep also encodes in the *next* render and sends at the following feed — `bt_keep.c`'s own
  first lines — the same one-block delay the handoff has), only per-frame granularity under a claim lock whose header
  says it "has not run on two real cores yet", for +1,280 B of pool and a vendored change. And what it costs today is
  nothing: with the flag off the stubs do not survive to the image (checked in `reson8.dis`), so deleting the mechanism
  would reclaim no byte — it would only put a deletion on the replay list.
  The refusal is `base/tools/build.py bta_jobs_flags()`, with that reason in its message, and
  `base/tests/bta_jobs_flags_test.py` pins it (`bta-jobs-flags`, in `make test-base`): each shape of the setting stops the
  build and says why. Both are in "What we carry on top" below, so a re-vendor replays them.
- ~~Our `app/web/emu/index.html` still preconnects `fonts.googleapis.com`~~ — **done 2026-11-27**, the way `61ab59e`
  did it: the page links `../fonts/fonts.css` and the build copies fm1-base's bundled Barlow there
  (`base/tools/build.py build_web`: `SRC/web/fonts` → `build/fonts`, already vendored with that commit), so the
  emulator makes no third-party request. `tests/host/outside_hosts_test.py` (`outside-hosts` in `make test`) keeps our
  pages so, using fm1-base's own analysis (`base/tests/outside_hosts_test.py`) and adding the fonts-link check; it
  fails on the old page (six findings on its three link lines — the hosts' names and URLs — and the missing
  `../fonts/fonts.css`), refuses an empty scan, and pins the bundled tree **by its bytes** (`FONTS_SHA`: the stylesheet
  and the four weights, fm1-base's and unmodified — a CSS-level check of a file we do not own is a parser and then its
  blind spots, and each attempt at one was a version of this guard). **It scans our sources only**: the built page is the source page with `{{NAME}}`/`{{PANEL_JS}}`
  substituted, and its fonts tree is `base/web/fonts`, which fm1-base's own test already scans, so a shipped page
  cannot name a host that those do not — and a guard over the built copy would only add the states of "did this run
  build one".
  `sh build.sh --web` built and `emu` passed with the fonts in place (`app/build/fonts/`, next to the page).

## Round 2026-11-25: `h1`, engine 7 — h1's TIDE and KNOT

Not a sync round: a new upstream, taken once and ours after (the design's §1: ported by hand when worth it, never
tracked). Design the h1 engine, plan
its first landing, evidence [46](../reson8/46-h1-engines.md).

| Source | Head | What was read, and taken |
|---|---|---|
| h1, [jakehandy/h1](https://github.com/jakehandy/h1) `main` (MIT, Copyright (c) 2026 Jake Handy), checked out at `../h1` | **`c7734d9`** (0.3.2) | `core/inst_tide.c` and `core/inst_knot.c`, each up to its `---- picture` line; of `core/mathx.h` and `core/dsp.h` the helpers those two use; of `core/internal.h` the `Blk`, the `Voice` fields they read and the `InstDef`'s sound half; the TIDE and KNOT rows of `core/synth.c`'s `algo_gain` (`:23`); `LICENSE` |

### Path mappings

| Source | Here |
|---|---|
| `core/inst_tide.c`, `core/inst_knot.c` (sound halves) | `app/dsp/h1/tide.c`, `app/dsp/h1/knot.c` |
| `core/mathx.h`, `core/dsp.h` (the helpers used) | `app/dsp/h1/h1_dsp.h` |
| `core/internal.h` (`Blk`, `Voice`'s read fields, `InstDef`'s sound half) | `app/dsp/h1/h1_inst.h` (`h1_blk_t`, `h1_voice_t`, `h1_inst_t`) |
| `core/synth.c` `algo_gain`'s TIDE and KNOT rows, `InstDef.gain` | `TIDE_GAIN`/`KNOT_GAIN` and `gain` in each `h1_inst_t` |
| `LICENSE` | `app/dsp/h1/LICENSE` |
| the files above, unchanged, with `core/h1.h` and `core/gfx.[ch]` so they link | `tests/host/h1_ref/h1/` — the gate's reference (`tests/host/h1_ref/SOURCES.txt`) |

### What was adapted, and why

1. **An instrument's per-block parameters are the caller's.** TIDE's file-scope `static struct {…} D` and KNOT's `N`
   are `tide_par_t` and `knot_par_t`, written by `block(void *par, …)` and read by `note` and `render` through a `const`
   pointer. RESON-8 runs a voice on whichever core takes it, and two tracks may play one instrument with different
   knobs: per voice, nothing an instrument writes is shared.
2. `Voice`, `Blk`, `CTRL`, `NALGO` are `h1_voice_t`, `h1_blk_t`, `H1_CTRL`, `H1_NALGO`; `InstDef` is `h1_inst_t`, which
   carries the instrument's names in lower case (the panel's), `knob0`, `gain`, its `algo_gain` row and `par_size`.
3. **No sine table** (the h1 plan's Task 1b): `tsin` is RESON-8's quick polynomial (`synth.c`
   `sin_q`'s curve), not h1's 2,049-float table, which `dsp_init` built at boot. In a blind round of all sixteen
   algorithms (`build/h1-sine/`, `tools/h1_round.py sine`) the owner heard no difference on any row, the control
   included. The reference carries the same substitution (`tests/host/h1_ref/patches/tsin.patch`). Since the one-sine
   change (2026-11-25) `tsin` calls `app/dsp/qsin.h` `qsin` (the same expression on fastmath's floor and abs: the gate's
   144 cases byte for byte, the reference unchanged).

4. **TIDE's filter is the track's** (design §5): `tide_render` loses its state-variable filter and everything that only
   fed it — the cutoff and Q, the octave terms (SURGE's swell of it, the bloom after the note, each algorithm's), the key
   tracking, the cutoff's smoothing (`s[4]`), STORM's wandering cutoff (`s[5]`) and ECLIPSE's and FOG's band-pass mix.
   GLOW and HALO offset the track's cutoff (7.3 octaves over the knob, TIDE's own span) and resonance (linearly: HALO's
   own curve was quadratic) from their defaults (`h1_knob_off`, `synth.c voice_chunk`). The reference carries the same
   cut (`tests/host/h1_ref/patches/tide-filter.patch`, applied to a scratch copy).

5. **Sines by rotation** (the 80 % line's rung 2, 2026-11-25): KNOT with no WARP and TIDE's sub and shimmer turn a
   rotation each sample, set once a call from h1's accurate `sin_turns` (start and step), instead of a sine every
   sample; −57 to −64 dB from the polynomial's output. The reference carries it (`knot-rotate.patch`,
   `tide-rotate.patch`).

6. **What the knobs and the algorithm make alone is `block`'s**, worked out when `h1_blk_t.moved` says a note started or
   a knob of the voice moved (h1 makes it every call, partly in render): KNOT's decays, ratios, levels and WARP; TIDE's detuned
   ratios, SURGE's rate and depth.

Nothing else: the gate (`tests/host/h1_match.sh`, 144 cases against `tests/host/h1_ref`) holds the two sides byte for
byte.

### The same round, PIP (h1's third instrument; plan h1's PIP)

The same pin, `c7734d9`. `core/inst_pip.c` up to its `---- picture` line → `app/dsp/h1/pip.c`; `algo_gain`'s PIP row
(`core/synth.c:29`) → `PIP_GAIN`; of `core/mathx.h` `maxf` and `iclamp` join `h1_dsp.h`; `inst_pip.c` unchanged → the
reference (`tests/host/h1_ref/h1/`). Adapted, beyond 1–3 above:

7. **PWM's sweep is the track's clock.** h1's `pwm_ph` is one phase for all of PIP's voices, a file static `pip_block`
   moves on. Ours: `h1_inst_t.clock` moves it on per track (`synth.c` `synth_prepare`, one core, `trk_t.h1clk`), `seed`
   copies it into a voice's `pip_par_t.pwm_ph` at its note, and `pip_block` moves the voice's copy on with the same
   expression (`pip_pwm_step`). The reference's file static would carry over between cases in one process:
   `tests/host/h1_ref/patches/pip-reset.patch` adds `pip_reset()`, which `h1_ref.c` calls before each PIP case.
8. **The wave table is built once** by `pip_init` (`h1_init`, from `synth_init`), not on PIP's first block: two cores
   could race to build it. The same arithmetic (h1's `sin_turns`).
9. **CRUNCH is the track's Character amount** (design §5: `post` → the Character stage where a type matches; `crush`):
   `h1_inst_t.char_knob` 3 offsets `TP_CAMT` from its default in `synth.c` `char_prep`. `pip_post` is not ported.

The gate: 192 cases (PIP's 48 added, the 144 unchanged) byte for byte.

### The same round, LAVA

From `c7734d9`, `core/inst_lava.c`'s sound half → `app/dsp/h1/lava.c`, with the full source copied unchanged
to `tests/host/h1_ref/h1/inst_lava.c`. The waveform folder and per-algorithm state-variable filter stay together
as described in the LAVA plan. The filter helpers come from
`core/dsp.h` and `core/mathx.h`, and the gains from `core/synth.c`. The port seeds each voice's wobble and PWM
phases from its track. `lava_knobs` makes what the knobs and the algorithm make alone when `h1_blk_t.moved` says a
note started or a knob of the voice moved. `lava-reset.patch` clears the reference's file-scope phases between cases.
The kernel gate compares 245 cases, including 53 LAVA cases and the unchanged 192 prior cases.

### The same round, TURBO

From `c7734d9`, `core/inst_turbo.c`'s sound half → `app/dsp/h1/turbo.c`, with the full source copied unchanged to
`tests/host/h1_ref/h1/inst_turbo.c`; the picture is not ported. Adaptations (TURBO plan):
h1's `T` is the caller's `turbo_par_t`; its three file-scope phases (the tape's wow and flutter, ARCADE's sixteenths)
are the track's instrument clocks, seeded into each voice; TURBO keeps its own filter (the per-note pluck, DRIVE before
it, GLARE also the FM index); `turbo_render` is h1's set-up and then one loop per algorithm with its state in locals
(the design's §7.4), the same arithmetic. What the knobs and the algorithm make alone (the detune's ratios, GLARE's
cutoff or whole filter, the FM index, DRIVE, the pluck's fall: h1 makes them in render, every call) is `turbo_knobs`,
run by `turbo_block` when `h1_blk_t.moved` says a note started or a knob of the voice moved. `softclip` (`core/mathx.h`) and `VEL_FM` (`core/internal.h`) join
`h1_dsp.h` unchanged. `turbo-reset.patch` clears the reference's file-scope phases between cases. The kernel gate
compares 293 cases: TURBO's 48 and the unchanged 245.

### The same round, KOI

From `c7734d9`, `core/inst_koi.c`'s sound half → `app/dsp/h1/koi.c`, with the full source copied unchanged to
`tests/host/h1_ref/h1/inst_koi.c`; the picture is not ported. Adaptations
(KOI plan): h1's `K` is the caller's `koi_par_t`; its `post` (SINK's water:
two one-pole low-passes in series, a file-scope state on the instrument's sum) runs inside each voice, its state in the
voice's `s[11]`, `s[12]`, zeroed at a cold note and kept by a warm retrigger — the filter is linear, so the voices
filtered apart and summed are h1's sum filtered, and it sits before our amp envelope;
`koi_render` is h1's set-up (the part only the knobs move worked out by `koi_block` when `h1_blk_t.moved` says they
did, SINK's apart from the other three's) and h1's loop as one pass a partial over the block, its state in locals and
h1's sum in h1's order (the design's §7.4); a partial whose level is 0 (over 0.42 of the rate, DROPS's fourth, the
second bar at RIPPLE 0) has no pass, its phase and decay still moving on, `att` once the attack is done and `amp`
outside RAIN are left out (each exactly 1 there), and `tsin` on a phase in [0, 1) folds with one compare
(`koi_sin`: the same bits on every float there) — the same arithmetic (the optimization round, 2026-12-09). `H1_TAU`
(`core/mathx.h`) joins `h1_dsp.h`. `koi-reset.patch` clears the reference's file-scope water between cases, and the
reference runs h1's `koi_post` on the voice's block after each render. The gate gains `off@F` (the voice's gate 0 from
frame F on, h1's `voice_off`). The kernel gate compares 349 cases: KOI's 52 and the unchanged 297.

### The same round, URCHIN

From `c7734d9`, `core/inst_urchin.c`'s sound half → `app/dsp/h1/urchin.c`, with the full source copied unchanged to
`tests/host/h1_ref/h1/inst_urchin.c`; the picture is not ported. Adaptations
(URCHIN plan): h1's `B` is the caller's `urchin_par_t`, worked out when
`h1_blk_t.moved` says a note started or a knob of the voice moved. The render caches key scaling and frequency on either side of CHAOS's wobble.
It computes the modulators in a shared pass, then selects one of five carrier loops per 32-frame block. Each keeps
h1's amplitude ramp. The separate flat loops cost 1,540 B in the first trial and were omitted.
[Record 79](../reson8/79-h1-urchin.md) covers the subsequent changes to the port and the flash budget.
The fourth phase moves on in every wiring, and `s[3]` is
written back by CHAOS alone (h1 copies it in and out unchanged elsewhere). h1's `rsqrtf` and `sqrtfx`
(`core/mathx.h:29-40`) join `h1_dsp.h` — h1's seed, not `fm_rsqrtf`'s. Nothing is patched on URCHIN's behalf: no post,
no clock, no file state, so its row is h1's file as it stands. The gate gains `algo@F A` (the block at frame F is
algorithm A's, with a warm note() after it, its draws swapped as `retrig@F`'s). The kernel gate compares 410 cases:
URCHIN's 57 and the unchanged 353.

### The same round, INK

From `c7734d9`, `core/inst_ink.c`'s sound half → `app/dsp/h1/ink.c`, with the full source copied unchanged to
`tests/host/h1_ref/h1/inst_ink.c`; the picture (the scroll under the brush) is not ported. Adaptations
(INK plan): h1's file-scope `I` is the caller's `ink_par_t`, 24 B, made when
`h1_blk_t.moved` says a note started or a knob of the voice moved. h1's
file-scope `ink_last`, where the next cold stroke starts, is the track's word (`trk_ctl_t.h1_last`, seeded from the
instrument's `last_init`, h1's 60, at `synth_init` and on an instrument change), captured at each note's request into
`voice_t.h1_last` and handed to `seed` at the note; `ink_note` reads it for a cold note and writes no track value (h1's
final `ink_last = v->target` is the adapter's, at the request). INK's filter is the track's (the design's §5): the
state-variable filter is gone from `ink_render` with the cutoff and Q that only fed it — PRESS's 4.6 octaves, the key
tracking, the bloom after the note — and `lo = x` for every algorithm, as h1 gives FLUTE, WHISTLE and THEREMIN; PRESS
offsets the track's cutoff instead (`cut_knob` 2, `cut_span` 4.6). ERHU's second filter (`svf_set(&f2, 1250, 4)` and the
band-pass mix, the snakeskin) stays in the voice, `s[6]` and `s[7]` its states. h1's per-sample switch is eight loops,
one an algorithm (the design's §7.4), each with its oscillator, breath, drive and output gain as constants and its
state in locals; WHISTLE plays the note's pitch an octave up, THEREMIN's slide is 2.5x slower, GLITCH's pitch only
moves in jumps (its timer `s[5]`, its pitch `s[4]`, its draws the voice's). `ink-filter.patch` applies the same cut to
the reference and `ink-reset.patch` adds the `ink_reset()` that `h1_ref.c` calls before each INK case (h1's `ink_last`
is a file static; one process plays every case). The kernel gate compares 463 cases: INK's 53 and the unchanged 410.

### What was not taken

- The pictures (`draw`), the UI, sequencer, looper, arpeggiator, effects, limiter, layers and saved state (design §2).
- Every other instrument: each comes with its own plan (design §9). PIP's picture and its `post`.

## Round 2026-11-27: the three upstreams; LOOM's five fixes

Ranges read: LOOM `22d9613..9ed457d` (183: 182 changes and one merge), fm1-base `2bb8e74..f4bd9c5` (53), felucca-bsp
`2bd9dbe..fdd709f` (6). The standing rule applied again — **take the fixes, skip the features** — and the range's
bulk is a feature: the "room" branch (one effects list, the MOD track, the master filter, the pages-and-filters work) came
into `main` through one merge (`706cbf3`), with LOOM-8's own engines beside it. What this tree could take of it is the
five fixes below; the rest keeps a revisit condition.

### How the base and the BSP arrived

The 2026-11-24 method, unchanged: a scratch repository with the last upstream commit both trees share (`2bb8e74`,
`2bd9dbe`) as the base, this tree's vendored copy as ours, the new head as theirs, merged and resolved by hand. The
files this tree does not vendor are left out of all three commits (`.gitignore`, `.gitmodules`, `NOTICE`, the `bsp`
gitlink) so they neither add nor delete anything; `base/bsp/` is its own three-commit scratch, and the two `.github/`
trees are left where the import put them (`base/`'s untouched, the BSP's keeping upstream's new workflow file:
upstream's CI is its own).

**Three conflicts, all theirs-and-ours in the same lines:**

| File | Theirs | What the merge keeps here |
|---|---|---|
| `device/main_fm1.c` | `cpu_396`/`plat_cpu_396` (`APP_CPU_396`), `update_sysex_end()` at the update's start, `usb_net_boot()` | the rated clock's own `clock_fix` comment; `cpu_396` vendored and **off** (`#if FM1B_CPU_396 \|\| defined(APP_CPU_396)`, neither defined here: a firmware here never sets the clock); `update_sysex_end()` and `usb_net_boot()` kept |
| `host/plat_host.c` | `wifi_own_forget()` in the host's boot | our `APP_SPLASH_FRAMES` splash rule, the Wi-Fi line added after it |
| `tools/build.py` | `OPEN` (the open toolchain chosen by `fm1.toml toolchain = "open"`) in `use_docker()` and `tc()` | our native-LLVM path first (`llvm_toolchain()`, its own tool names and options), then theirs' `OPEN`, then the container branches |

82 files changed in `base/` and fifteen in `base/bsp/` (15,812 and 1,950 lines, nearly all of it new: the own Wi-Fi
stack (`wifi/`, `device/wifi_own*.c`), Ableton Link (`link/`, `examples/link/`, GPL-3.0-only as a whole, opt-in), the
USB network (`usb_net`, the CDC-NCM adapter in the BSP), `PLAT_SPARE` (`.spare`, NOINIT's room past the records),
`app_steps`/`app_clear_end`/`extras` for the package, `audio_ahead`'s rework (a late render run plays whole; the
`audio_behind` count is gone and accepted-and-ignored), the CPU-396 hook, the toolchain option, the loader's extra
regions (`ldr_xres`) and the BSP's Wi-Fi MAC. Built at that point alone: image **555,504 B** (555,392 at HEAD: +112),
free SRAM 23,184 B, build `03741AAC`.

### LOOM — 183 commits, five taken

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `ceab2db` | The scales' divisions by 12 out of line (`mod12`, `fdiv12`): the open pi32v2 LLVM makes them 64-bit multiplies, inlined among the scale masks' 16-bit loads | **taken, and extended here** | The CPU fault of `bsp/docs/CPU.md` (it crashes the firmware) and our build is the open LLVM's: the same finding, and our build reported **nine** functions with the pattern, not two. See "The 64-bit multiply" below |
| `b8edf3f` | A mute's CC is a switch with CC IN endless too: 64 or more mutes, less unmutes, so a pad's 0 / 127 works (#39); "a turn of nothing" skipped per parameter, not per message | **taken** | A toggle pad never muted on this tree either (0 unmuted, 127 signed -1 muted). Our 2026-11-22 mute-echo guard existed only because an echo's 127 read as -1; with a switch an echo repeats the state it reports, so the single-slot guard went — and came back as a **ring**, oldest first (`app/mute_echo.h`), when the review showed an outdated echo flipping a state the hand had moved on from (the review's findings, below). `ccendless.xy` gained upstream's case, `muteout.xy` the switch's endless section, the delayed pair and the window's edge |
| `a308c4f` | A fourth kit track says it is silent: `eng_kit_silent`, "T4 SILENT 3 kits at most", the Engine page's line, and a freed unit goes to the first silent kit (`dl_rehome`) | **taken, the words only** | Our engine has the same three units (`NDL 3`) and said nothing: a silent track, no explanation. The message, the page line and `dl_rehome` (a unit freed by another kit's engine change goes to the first silent kit — it never did here either) are ported; upstream's faded-pads picture (`973c749`) is not (see below). `kits4.xy` written here |
| `0352394` | PRESETS steps through the user presets from the preset picked last, not from the first factory sound of that name | **taken** | The same defect: a user preset keeps its factory sound's name, and `preset_step` found its place by name, so from U1 a turn went to that sound's neighbours. Ours also checks the h1 instrument; `userpresets.xy` written here |
| `76eca7c` | A kit step's pitch is each sound's: KNOB 4 turns the shown sound's own (`LANE_TUNE0 + k`, only while it differs from the step's), alone the step's; a sound taken off or recorded fresh loses its own (#43) | **taken** | The same defect on a page we keep: turning the snare's pitch moved every sound on the step. Nine files, no format change (the lanes are notes: `lane_is_step_note`), `seq_test`'s case and `edits.xy`'s three turns with it |

**Skipped, and its engines are absent:** `f13e62b` (a preset loaded starts the track's next notes afresh, upstream's answer to a
lace hit struck into the last sound's ringing). Our preset path is `engine_set_all` → `C_ALL` → `apply_all`, which
silences the track (a release, not a cut) and re-takes a kit unit, which is not the same thing: it does not
guarantee `eng_init` on a same-engine restart, so a new note can still begin on an old state's tail. Revisit if that
is heard on a preset change; then upstream's `synth_sound_new` is the model.

### The 64-bit multiply: the build's note is an error now

**Retired 2026-12-16** (owner; branch `mul64-retire`): the check is gone (`6f802f5a`), the SBC product is AOSP's
64-bit form again (`df239cb9`), and the sequencer's divisions (`ceab2db`'s `mod12`, `fdiv12` and our `udiv24`,
`umod24`, `sdiv99`, `sdiv100`, `udiv100`, `umod100`) are `static inline` again, a local divergence from LOOM's
`noinline`. Why: [`bsp/docs/CPU.md`](../../base/bsp/docs/CPU.md) (one unit's crash with JieLi's clang at 360 MHz;
unit 1 ran the shape clean with pi32v2 LLVM 23.1.7-4 at 320 MHz; the cause not known). A re-vendor keeps them inline.

`bsp/docs/CPU.md`'s fault (a 32x32->64-bit multiply inlined among 16-bit loads leaves a register a bit off now and
then: the firmware crashes) has been a **note** in the vendored `tools/build.py` since 2026-11-24, and our build
reported nine functions with it: `muladd` (micro-ecc's `uECC.c`, pairing), `scale_step` and `scale_snap` (`seq.c`:
the scale masks), `seq_advance`, `step_at`, `at_tick`, `step_off_tp` and `stale_at` (`seq.c`: `x / 24` and `x / 100`
as magic multiplies), and `SBC_FastIDCT8` (the A2DP encoder's IDCT).

All nine are clean now, and the note is an **error**: a new one fails the build (the waiver is `fm1.toml
mul64_check_skip`, `vsnprintf`'s built in, per `AGENTS.md`'s rule that a recurring failure fails the build rather than
being re-found). What each took:

- **`seq.c`**: `mod12` / `fdiv12` (upstream's `ceab2db`, ported), and the tree's own `udiv24` / `umod24` / `sdiv99` /
  `sdiv100` / `udiv100` / `umod100` — `noinline`, so no 16-bit load (a scale mask, a lane) sits beside the product.
  The sequencer's per-step and per-block work pays a call; nothing runs per sample.
- **`bt/br/sbc/sbc_dct.h`**: `SBC_MULT_32_16_SIMPLIFIED` through `sbc_mult_32_16` — the encoder's IDCT, once a block
  while streaming. The same product, so the same samples.
- **`bt/br/uECC.c`**: `muladd`'s product through `uecc_mul_wide` — Bluetooth pairing only.

`dsp_hash`: 603 cases, 0 differ, before and after. Image: the nine helpers and the code they replaced are 1,768 B
smaller than the same tree with the multiplies inline (555,504 → 553,736 at the seq step).

### What the round cost and passed

`make build`: **image 554,572 B** (555,392 at HEAD: **−820 B**), free SRAM **23,152 B** (−32), RAM code 29,664 B,
`.data+.bss` 94,780 B, pool 327,536 B; the loader 15,100 B and `ota.bin` 12,981 B (15,624 and 13,428 before the extra
regions' windows were closed); build `882D4F88` on this tree as it stood (the id hashes the generated sources, so a
clean build of the same sources reports another: the sizes and the SRAM are the round's claim). Where it went: the
base's own changes +112 B, the nine helpers −1,768 B, the five LOOM ports and the review's fixes +~840 B (the kit's
pitch lanes, the silent-kit words, the echo ring's 64 B of SRAM), the loader −447 B.

`make test`: every unit and every scenario, green (the new `kits4`, `userpresets`; `ccendless`, `muteout` and `edits`
extended). `dsp_hash`: 603 cases, 0 differ. `make test-base`: **117** targets, 0 failures, 5m18s at `-j4` — the Wi-Fi
sub-suite is one `run wifi` target now (called unconditionally, every `ONLY=` run of another test re-ran its eighteen
builds, and `-j4` had four targets writing its one directory: that was this round's "failures", all of them logs that
said `ok`), and `bsp-ldr-bounds` is new (about four minutes of the five on its own). `make check` passes
(`repo-check`, `docs-check`, both lints, `git diff --check`). `git diff --check` over the staged range reports
`base/wifi/wifi_ap.c`'s blank line at EOF: upstream's own, left as upstream has it (as `base/lib/fatfs/*`'s whitespace
is).

### What was skipped, and when to take it

Each row covers the shas it names; the round left nothing in either range untriaged.

| Shas | What it is | Decision | Revisit when |
|---|---|---|---|
| `c1390d0` `f6174ee` `1747b4f` `84d40bf` `c9bcbe6` `949e1fb` `aac98e6` `2da6f37` `305dc27` `543e088` `1cd50e7` `4799443` `a93e5aa` `4e8f7df` `cb4bf4d` `ae8dc29` `d5abb9c` `36ab419` `47e54b3` `e2cca3f` `28bc4c4` `b91edc0` `d6d59e3` `8720ed9` `ebee5a9` `eb136ea` `1c4aad5` `8e7ef8b` | **The one effects list** (`cb4bf4d`'s master half: ported by landing 5a, 2026-12-04, section "Landing 5a" below): one catalog and library (`dsp/efx.c`) for a track's two slots, FX I / II and the master; one memory pool of 78 × 2 KB; the slot pages; project formats 27–30 | **skipped as a sync; taken as landing 2** | It was worth its own landing, not a sync, and landing 2 is it (2026-11-30, [56](../reson8/56-effects-list.md)): the catalog and its rows, the pool at the count this build could hold (66 blocks, not 78), the slots (two a track, the two sends, the master's colour), the one slot page, the converter. Not in it: the delays' wobble/smear, the rumble (a master-band row, landing 4's band), and upstream's 78-block pool. **The kit half of `543e088` (`synth_kit_slots`) is ported by landing 8** (2026-12-02, [66](../reson8/66-kit-slots.md)): a kit's Insert 1 and Insert 2 on its pair; path mapping and verification as in 66 (`synth_kit_set`/`synth_kit_slots`/`synth_kit_ring`, `dsp_hash` 624 with 14 moved by design, `kit_floor_test`). **`8e7ef8b`'s bench is taken by landing 4** (2026-12-02, [68](../reson8/68-residual-catalog-rows.md)): `tests/host/efx_bench.c` over this tree's runner, the host's instructions a sample, a guide |
| `6093eee` `822cb6a` `ad7e73d` `0b50254` `d9f1db2` `43e103f` `0bb71e5` `bca430e` `7a61b34` `a067766` `6c738f3` `2ab9df7` | A track's **insert** page and its effects (tremolo, phaser, univibe, rat, autowah, juno chorus, echo), the **rumble** (rebuilt four times), presets carrying an insert; the bus's character, a mono bus once, the voices split across the cores | **the inserts and the rumble: ported, adapted (landing 4, 2026-12-02, [68](../reson8/68-residual-catalog-rows.md)); the rest skipped** | The six rows (tremolo `7a61b34`, autowah, univibe and rat `bca430e`, juno `43e103f`, rumble `0b50254`/`d9f1db2` and `ad7e73d`'s rumble part) from **`6bcf91c`**'s kernels, a track's Insert 2 tail (`origin/main:app/dsp/synth.c:4640-4656`, `:4791-4818`) and the slot pictures. Path mapping: `app/dsp/efx.c` `ins_one`'s cases → `app/dsp/efx_ins.c` (one function a row, the third path of `slot_render`); `efx_insert`'s call rule → `efx.c` `row_render`; the rows → `efx.c` `EFX[]`, ids 13..18 appended, upstream's list order through `EF_ORDER`; `app/pages.c` `draw_slot`'s branches → `app/pages.c` `draw_slot_pg`; `slot_info`'s list hold → `ui.c` `efx_knob_top`. Adaptations: the third path beside fx.c's five, upstream's call rule kept (once a stretch at mix 127, 32-frame pieces below; juno and rumble mix themselves), a send's HP/LP before the row; the rows' state in the character's union (`efx_ins_st_t`, inside `EFX_SLOT_BYTES`); the mono pair once (autowah, univibe, rat; tremolo's one ramp at pan 0), bit-exact; rumble's loop past the duck (bit-exact) and its folded constant (−144.5 dBFS); juno's steady form measured (−1.9 %) and not kept; the tail on Insert 2 only (a tail's block runs Insert 2 alone, a kit's too; upstream's ring-out also runs the character's states down, not taken); rumble's ring by its two quiet counts over the network (input heard within ~0.53 s, reads above −60 dB within ~0.37 s), not upstream's `slot_awake`; juno at mix 0 the dry exactly. Ladder steps: none taken (rat's one-Newton clip and base-rate clip, rumble's drive once in 16 frames and its output at 1/8 rate, univibe's coefficient table stay levers; one quick unit pass put rat +1.5 and rumble +0.7 points over the chorus, the bar waived by the owner). Verification: `efx_ins_match` against `6bcf91c`'s kernels frozen in `tests/host/efx_ins_ref` (bit-exact, rumble within −144.5 dBFS), `dsp_hash` 640 = 624 unchanged + 16 new, `slot_pic_test`, `synth_test`'s tail and join cases, `engine_slot_test`'s rumble on a kit. **`ad7e73d`'s kick feed is ported by landing 8** (2026-12-02, [66](../reson8/66-kit-slots.md)): `drumline_render_kick` → `drumline_render`'s `kick` argument; no shared kit while a slot hears kicks, the feed in the first core's pair; rumble hears it since landing 4. **Skipped**: the bus's character, the mono bus once and the voices split across the cores — CPU layout for voices this tree schedules differently — and presets carrying an insert (our presets are ours). Revisit: Insert 1 holding any row is a store change of its own; the master holding the rows is landing 5 |
| `2b007ca` `fd86d23` `c40d4d2` `3a0c7ac` `118ed9c` `b7681e5` `2a7a649` `cb24f02` `d967346` `867b8aa` `50fa4c3` `1278e06` `801995f` `8e49f3f` `63da01e` `ce0514d` `5a5942c` `3b6fb68` `e85cc0d` | **The MOD track**: an aux track of automation lanes (8 patterns, a scale, step or glide a lane, targets chosen or learned), its page and SEL list, project format 32, the techno demo driving the 303 with it | **ported 2026-12-05 (landing 6)**, as MOD stands at `0c03d2b`: this range holds two of MOD's commits and most of it landed after it; the commits taken are the MOD spec's table ("The landing, mapped to upstream"), the demo (`3b6fb68`) and the notes (`2b007ca` `fd86d23` `c40d4d2` `3a0c7ac` `d967346` `1278e06` `801995f` `e85cc0d`) not | Was skipped as a feature wanting its own decision; the programme took it as landing 6 (upstream's shape), and the port is "Landing 6" below ([71](../reson8/71-mod-track.md)) |
| `1642ee5` `fdfddc0` `b41d5db` `ae0f33d` `b255529` `7c5bb50` `56483de` | **Three master filters, one resonance**: a DJ filter on the drums, one on the mix, the GLO page, four master values, project format 31, CC 30/31/74/71 | **skipped**; **ported in landing 5b, 2026-12-04** (below), the kit-sends half of `fdfddc0` / `7c5bb50` not taken | A feature on the master. Note the cost it carried: a second loop in the master's RAM code (`master_tail_f`, added by `b41d5db`, dropped again by `ae0f33d`), and this tree's master (`app/dsp/fx.c`) is its own — a port with a measurement, not a take |
| `9bf1765` `f7c62c3` `796d488` `b59c6ee` `701fd7b` `e30b671` | Mix's **global mutes and "wet only"** (a mixer state beside the scenes' mutes, a wet-only throw) | **skipped; `f7c62c3` and `796d488` ported by landing 7b** (2026-12-03, section "Landing 7b" below; `9bf1765` `b59c6ee` `701fd7b` `e30b671` are their spec notes) | A feature; the mute semantics of scenes are this tree's own (and the CC 9 switch above is the part of the mute work that is a fix) |
| `64ec2b1` `3574aca` `541aca7` | Pages, filters and reset: three filters of one resonance, HOME + knob resets, the centre catch (and its big-turn fix) | **taken after the round, the filters left** | The pages, the reset and the catch landed as the capability programme's landing 1b (below); the three master filters stay with landing 5 |
| `0c888e3` `f823f6c` | The arp's **1/4D** (a dotted quarter; older speeds converted) | **skipped; `f823f6c` ported by landing 7b** (2026-12-03, section "Landing 7b" below, with no converter; `0c888e3` is its spec note) | A feature with a data conversion; cheap to take later if the owner wants it |
| `1fae59a` `bf19dbd` `c54ba4a` `7c07efd` `5d785b4` `e094edf` `b06e99d` `3bd2bb4` `22a7f5a` `bfadb36` `956aa03` `f58940e` `bb89eeb` `d1a30a2` `41dc038` `d0fadc9` `41a6c7d` `9f4da9d` `feebbd1` `76bf05a` `2ad118f` `0fbdbf8` `2bc1ff2` `1cdd2a4` `75ff21d` `16f684b` `a05aebd` `e485c7a` `e25f4eb` `9ea1cf4` `218e0b6` | **LOOM-8's engines**: tartan (a chord per key), lace (a modal resonator) and velvet, tulle (granular), knit's analog and Mod page, rayon's Ops page, five shared resonator voices; their pictures, presets and manual lines; LACE MODES | **n/a** | These engines are subtracted here (`dsp/synth.c`: hybrid, pm, pulse, lofi, frames, h1), and `AGENTS.md`'s Reduction rule keeps it so. Nothing to port; the h1 band is this tree's engine route |
| `973c749` | A silent kit's **Engine page**: its pads faint and bare behind a box, SILENT | **skipped; ported by landing 7a** (2026-12-03, section "Landing 7a" below) | Our page says it in words (`a308c4f`'s line); This tree has `pic_drumline`, but not `PIC_VEILED` nor `kit_silent_veil`, so the picture half is a drawing it would have to grow. |
| `0098a06` `fc4a1d5` `2597a49` `b84a4db` `68c8364` `27b9ca0` | **Master CLIP**: a soft clipper on Master EQ's fourth knob (drive into a knee, +8 dB at the top), CC 19 | **skipped; ported by landing 5a** (2026-12-04, section "Landing 5a" below; `0098a06` `fc4a1d5` are its spec and plan) | A feature on the master's chain; this tree's master is its own (`dsp/synth.c` master), so it is a port with a measurement, not a take |
| `69c6b13` `6dc6ec2` `befcf7b` `55afa84` `f32af1f` | A per-voice **low cut** (Play 2's knob 3), **envelopes to ~40 s**, Play's **retrig** mode, the installer's sample bank migration, 16 KB more app slot + the USB MIDI host off | **skipped; `6dc6ec2` and `befcf7b` ported by landing 7a** (2026-12-03, section "Landing 7a" below), **`69c6b13` ported by landing 7c** (2026-12-03, section "Landing 7c" below) | One feature each on pages this tree has, and the last two are LOOM-8's flash map and its sample bank: our map is [11](../reson8/11-flash-layout.md)'s and there is no bank here (`f32af1f`'s slot itself was taken our way on 2026-12-01, `38db9343`: no bank to migrate, no `app_clear_end`). |
| `7dd965f` `eb432e6` | Setup's **CPU 360 / 396** row, and the plan behind it | **skipped, and it stays so** | The rated clock's rule: the bootloader owns the clock, and 320 MHz at the bootloader's rails is the standing decision (`AGENTS.md`, `reson8/RATED-320.md`). The base's `APP_CPU_396` hook is vendored and must not be defined |
| `d11c500` `91ece73` `81af43c` `5eae139` `d5149de` `2b9040f` `c0dcf3e` `5947123` `07b07c1` `538f446` `5e376d1` `bd66029` `3a9b88c` `0fe7d3f` `4cb74bd` `31d79e0` `7f16f87` `ea60188` `bcdd6c3` `8b5d76e` `34509a9` `12f3c78` `3b916e5` `0eb69de` `c9c4274` `588b806` `0884ec7` `072cca2` `920784d` `a6d79b4` | The room branch's **flash and RAM work**: the canvas halved, the preset table, the engines' set-up and the sequencer's steps built for size, `size_fns`, the DSP's rooms to their structs, the kits' memory in `PLAT_SPARE`, `main_stack` 24 KB → 12 KB (measured), the cache's ways lent as RAM, exact-silence voices, the 909's voices ending early, lock ramps once a block, the profiler's parts | **skipped**, with two taken since and one tried | It moves the room branch's own structures (`efx.c`'s slots, its pool, lace, the three-filter master) which this tree did not have; **landing 2 built them, and its glides are `8720ed9`'s work** (2026-11-30). **`bcdd6c3` taken** (2026-11-29, 8,768 B back). **`7f16f87` tried in landing 2a and reverted**: a kit whose voices are shareable across the cores keeps its first-core sum in the bus pair until after its voice loop, so the row yields nothing (`4924ad4d`). **`8b5d76e`** (`main_stack`, wants a `stack_check` run here) stays this tree's own to measure and is now the named lever when a project hits the effects pool's refusal (12 KB ≈ 5.9 blocks). **`34509a9`** (the cache's ways as RAM) still wants a device run's confirmation. **`12f3c78`** (exact-silence voices, the voice part) **measured, not taken** (2026-12-01, [62](../reson8/62-exact-silence-voices.md)): our engines end or sustain their voices (felt and lofi's STEP end their own; pm, pulse, frames and h1 are held by our ADSR), so the quiet share is 0–0.15 % of an engine's sub-blocks and at most 0.025 % of a song's, under the 2 % bar; revisit when an engine whose held notes ring out to exact silence lands (a struck, plucked or modal h1 port, a tail pool on its own voices), with 62's count on its score. **`072cca2`** (a pattern's lock ramps once a block: 4.08 → 1.09 stretches a block, mean load 80.7 → 74.7 %) was landing 3 and is **ported** (2026-12-01, branch `lock-ramps`): see the section "`072cca2`, the lock ramps" at the end of this file. **Update 2026-12-06:** `4cb74bd` and `3a9b88c` are ported (see the [size and bus gains record](#cold-dsp-helpers-shared-math-and-bus-gains-2026-12-06)). **Update 2026-12-19:** `31d79e0` is taken (the DSP's rooms sized to their structs: free SRAM +1,520 B, image +28 B; see [the `31d79e0` record](#31d79e0-the-dsp-rooms-to-their-structs-2026-12-19)). |
| `14f357e` `fed6127` `cac1bf0` `15f5a08` `5def227` | Demos (the techno song), load tests for the new engines, the scenario sync | **skipped** | The four demo slots here hold this tree's own songs (harbor, mirrorball, dust, whale); upstream's techno is written for engines and a MOD track this tree does not have |
| `9ed457d` `c96b157` `9df2b0f` `dd1bc63` `ab4a5f9` `9a19d7a` `0c35b44` `50edd86` `f0b9e6f` `bf05620` `dd7db26` `4940f07` `82a0fb4` `bc9b433` `4498eb1` `4df8685` `f8c3092` `41439a8` | Handoffs and notes (the night's RAM/flash/CPU hunt, the soak, the 360 MHz measurements, the open toolchain's build), the manual's pass, `perf_read.py --stacks` and `crash_history`, `host.c`'s expects in its notes | **n/a** | Their measurements are on their tree and their engine set; this tree's bench (`tools/perf_read.py`, its own parts) and its build (native LLVM already) are its own. Their numbers are read as evidence, not carried |
| `5ff531e` | LOOM's own `base/` pin (fm1-base `3039770`, `PLAT_SPARE`) | **n/a** | A base pin is this repository's to make: `base/` was re-vendored to `f4bd9c5` above, `PLAT_SPARE` with it |


### The review's findings, and what they changed

`reviewer` blocked the round on two P0s and named three P1s and three P2s; `crosscheck`, a second read, found nothing
blocking and two P2 notes. Everything the two agree on is fixed or answered here.

**P0 — the vendored loader could write the reserved radio VM band.** The BSP's new `ldr_xres` (a package's extra
regions, type 102) accepted any whole-sector span of `[0xE5000, 0xFC000)`, and this tree's map reserves
`0xE7000..0xE9FFF` for the SDK's radio VM inside it (`app/app.h`) — a package carrying an entry there would have had
it written. Our map, our rule: the windows are a pair of defines now (`ldr_core.c` `LDR_X0_LO/HI`, `LDR_X1_LO/HI`,
overridable as `FL_APP_END` is), our loader build closes both (`tools/build.py build_loader()`:
`-DLDR_X0_HI=LDR_X0_LO -DLDR_X1_HI=LDR_X1_LO`), and `ldr_xres_len` counts a region no window holds as 0, which is
what upstream's own comment says and its code did not. The loader is 15,624 → 15,100 B (`ota.bin` 13,428 → 12,981)
for it. `ldr_bounds_test.c` gained a fifth configuration (`LDR_XRES_CLOSED`), wired as `bsp-ldr-bounds` in
`base/tests/run_tests.sh`, which never ran this harness before: the same package with two entries costs the install
the same sector erases as one with none, a sentinel in `0xE7000..0xE9FFF` survives both install paths, XDATA0's
closed window is untouched, and the progress bar ends where it started (a refused entry adds nothing to it). It is the
round's one slow target (~5 min; `LDR_BOUNDS_SAN=none` keeps the sanitizers out of the suite's run).
*Superseded 2026-12-09 (the flash map N = 8, spec 2026-12-09-flash-map-n8 §3, §4; merged 2026-12-15):* this tree's loader
no longer closes both windows. X0 stays closed, X1 opens at `0xEA000` (run B in USR; `-DLDR_X1_LO=0xEA000u`) and
`ldr_tail_ok` refuses a run B sector whose +0xF06/+0xF07 pair a partial program could read as an update request. The
harness's closed configuration is X0's now.

**P0 — a delayed pair of mute echoes re-applied an old state.** With the switch ported and the 2026-11-22 guard
retired, an echo that arrived *after* the hand moved on flipped the mute back and sent its own CC (our `127` and our
`0` both in flight: two extra CCs and a flicker). The guard returns as a small ring (`app/mute_echo.h`): the last eight `(track, value, time)` sends, an incoming mute
CC that matches **the oldest live** entry within 300 ms consumed once — oldest first, because a mirror echoes in order,
and scanning slots in address order let an old echo take a newer send's entry once the ring wrapped (the second read
found it; `tests/host/mute_echo_test.c` pins it and fails under the address-order scan). `muteout.xy` pins the echo
whose state still holds, the delayed pair and the window's edge. **The limits, stated rather than implied:** an entry
lives 300 ms and the ring holds eight sends; a mirror that repeats a value, or more than eight sends inside the window,
can still land a stale value; and a hand pressing, inside the window, exactly a value just sent is taken for its echo —
one turn lost, and since a repeated value changes nothing no CC goes out for it, so the loop that matters (a state that
flips and reports itself) does not start from one echo pair.

**P1 — a refused pitch edit could erase the pitch it was meant to keep** (inherited from `76eca7c`): `kit_pitch`
dropped the sound's own lane before it knew the step's could be made, so with the pool full it said `NO LANE LEFT`
*and* the pitch went back to 0. The destination lane is made first now, and nothing is dropped until it is
(`app/ui.c kit_pitch`). Its test is `tests/scenarios/kitpitch_full.xy`: a kit step whose shown sound is alone keeps a
lock of its own (turned while a second sound shared the step; step 2 holds that lock too, so clearing step 1 does not
free the lane), the pool is full (96 lanes; `lanefill 96`, a new host hook — 95 hand-written locks spelled out what the
hook says in a line), and the turn is refused: `NO LANE LEFT` said, `ktuneT.PAT.S.K` 3 kept, 96 lanes before and
after. It fails on the pre-fix order with the pitch at 0.

**P1 — a silent kit that became a synth kept its `eng_kit_silent` bit**: the publish ran only when the engine change
also changed the drum unit, which a silent kit's does not. `apply_param` refreshes it on every engine change
(`dl_rehome()`, moved out of that branch); `kits4.xy` appends the case (`param 2 0 2` after the silent kit → 0).

**P1 — the local `OPEN` merge broke `FM1B_TOOLCHAIN=open`**: `tc()` skipped the `cc` → `clang` rewrite for the open
toolchain, and our native branch then asked for `llvm-cc`. The rewrite is ours whenever `PI32V2_LLVM` is set, and
upstream's `open_tool` gets the bare name otherwise; `FM1B_TOOLCHAIN=open make build` passes here where it raised
`FileNotFoundError` before.

**P2 — the pre-update clock restore was under `FM1B_CPU_396` alone**, where upstream restores for either route. It is
under `FM1B_CPU_396 || defined(APP_CPU_396)` and asks `plat_cpu_396()` now, as upstream's does; neither route is
enabled here, so the rated build is untouched.

**P2 — the record's own corrections**, which this section and the rows above now carry: `f13e62b` is skipped because
the engines it was reported on (lace, cane) are absent, not because this tree's route is equivalent (`apply_all`
enters a release; it does not guarantee `eng_init` on a same-engine restart, so a new note can still begin on an old
state's tail); `master_tail_f` was `b41d5db`'s and `ae0f33d` removed it; this tree has `pic_drumline` but not
`PIC_VEILED`; the master's processing is `app/dsp/fx.c`'s. `F9816323` was a warm-tree id (a clean build of the same
sources reports another: the id hashes the generated sources too) — the sizes and the SRAM are the round's claim, not
the id. And the 555,504 B measured mid-round is the working tree just after the base merge: the commit that carries
it (`b1a1a265`) is 555,496 B and fails the new multiply gate on seven sequencer functions, which is why the app
commit is the fix.

**Answered, not changed** (crosscheck's two notes): `preset_step`'s name check can only lose the last pick when a
track's name stops matching its preset, and here a name is written only by a preset or kit load or a copy
(`app/ui.c`), so the pick stands; `cc_kit_send`'s `if (!d)` is upstream's own line (a CC equal to the last base
re-sends nothing, absolute or endless), kept, with the behaviour noted for a device check if a controller ever fails
to re-establish a kit's sends after a load.

### The second read of the fixes

A third pass reviewed the fixes above and blocked on two more, both reproduced and both now fixed:

- **The new fixture's XDATA0 entry was unaligned** (`0x95F00`, and its length too), so the loader refused it on the
  alignment check whatever the window said: that half of the test could not tell an open XDATA0 from a closed one
  (reopening XDATA0 alone still passed). It starts at `APP_HI` (a whole sector, a whole 16 KiB) now, and reopening
  XDATA0 on its own fails the case on both install paths (61 sector erases against 60). The progress bar is asserted
  too, so the "a refused entry costs nothing" claim is pinned rather than implied.
- **The echo ring matched slots in address order**, not oldest-first: after the ring wrapped, an old echo could
  consume a *newer* send's entry, leaving that send's own (in-order) echo unmatched — so a stale value landed and
  reported itself, the very loop the ring is for. The rule moved into `app/mute_echo.h` with the order in it, and
  `tests/host/mute_echo_test.c` (wired as `mute-echo`) pins it: its wrapped case passes with the queue and fails with
  the address-order scan. `muteout.xy`'s window edge now tests a value that really went out (it used to send 127 and
  probe 0, which tested nothing).
- **A P2 the reviewer found in the port** (inherited from `76eca7c`): a lone step's pitch returned to neutral left its
  now-empty lane allocated. It is dropped now (`kitpitch_lane.xy`: 0 lanes, one after a turn, 0 again).

Verified after: the loader harness in all five configurations **with sanitizers**, `make test` (the new `mute-echo`,
`kitpitch_lane` and the extended `muteout`), `dsp_hash` 603 cases 0 differ, `make test-base` 117/117, `make check`;
image 554,572 B, build `882D4F88`.

### Pages, reset and the centre catch, ported after the round (in `main` since 2026-11-27, `d7258ccf`)

The capability programme's landing 1b ([53](../reson8/53-upstream-capability-programme.md),
plan, record [55](../reson8/55-pages-and-ui.md)), from
`3574aca` and `541aca7` (their spec `64ec2b1`, upstream's `docs/superpowers/specs/2026-11-26-pages-and-filters-design.md`
§2–5).

- **Path mappings:** upstream `app/pages.c` `page_group` / `group_n` / `grp_page`, its `ui.glo_pg`, `A_GO_FX1/2` and the
  lists → ours, same file and names; upstream `app/ui.c` `knob_reset`, `centre_catch`, `tp_centred`, `tp_turn` and
  their call in `knob_do` → ours, same names; upstream `project_master_def` → ours in `app/project.c`.
- **Adapted:** no effect slots or catalog here, so `knob_reset` has no slot branch: an FX track's knob goes to its
  effect's own default (`fx_knob_def`, new, the tables `aux_defaults` uses) and an FX strip's level, pan and sends to a
  new project's; a kit key's model has no default (the review's: upstream's would reset the key to model 0). GLO
  has no Master FX or Master filter yet (Master color stays); FX has no Insert 2. The catch runs on centred track
  parameters only (no master filters). Character is named Insert 1 here (owner), the LFO and amp destinations with it.
  Setup's list gates Debug's knobs on `DEBUG_BUILD` (it counted GLO's pages, which the move made always true).
- **Not taken:** the three master filters and their GLO page, their catch and their resets (landing 5).
- **Verified:** `tests/scenarios/pages.xy` (the groups, GLO's memory, the lists), `reset.xy`, `catch.xy`,
  `insert1_say.xy`, the thirty scenarios that walk FX or GLO; `make test` 183/183, `make check`, `dsp_hash`
  unmoved, `make build` (image 555,600 B, `2C421FA6`). Both trees' screen-reader text compared
  (`tools/upstream_speakdump.sh`), every remaining difference in record 55 with its reason. No device run yet.

### Open questions this round raised

- **The ban is enforced by the build now, so it will bite.** `base/tools/build.py` fails on a 64-bit multiply beside a
  load. A vendored function that trips it needs `mul64_check_skip` in `app/fm1.toml` **with its reason**; none is
  waived today.
- **`muteout.xy`'s switch section is the readable record of the change**: an encoder's +1 (65) mutes, its -1 (63)
  unmutes, a pad's 0 / 127 does both, and an echo of what we sent is a no-op. The 2026-11-22 guard's residual (one
  turn eaten within 300 ms) is gone with the guard.
- The wiped `docs/EXPERIMENTAL.md` under the "on watch" item below: upstream removed the page, not the doubt.

## Round 2026-11-29: LOOM's release band, read before the effects list

Ranges read: LOOM `9ed457d..c9b9712` (**51 commits, 7 of them merges**), fm1-base `f4bd9c5..faa386f` (5),
felucca-bsp none (`fdd709f`, unchanged). **Reviewed to** moved to `c9b9712` / `faa386f` in this commit; **Ported to**
stood then, because nothing here had landed at the review. **Updated 2026-11-30:** the four commits this round placed
inside landing 2 have landed (`22b7acd`, `49dc1ef`, `1482b9e`, `b8ddf01`'s page line), and the LOOM row's *Ported to*
name them; what is left of the round is `e8292bc` as its own landing after the effects list. The reason the round came
first: three of its commits change the arithmetic, the saved meanings and the restore path that the
effects list's pool and converter are planned on.

Four LOOM commits are `base ->` mirrors (`90ba041` `86c494f`, `a698aea` `e4863fa`, `b0d758d` `5905582`, `bcc52b5`'s
fm1-base part): their content is the fm1-base range below and is taken once, in `base/`.

### The band the effects list is planned on (taken with landing 2)

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `22b7acd` (inside landing 2) | The delay's **1/4D**, and its lines twice as long: at most 1.01 s a side (`FX_DLY_LEN` 22400, was 0.5 s), so 1/4 plays whole down to 60 BPM and 1/4D down to 89. The TIME knob keeps 1/32 .. 1/8D where they were (a tenth each, 0..115) and splits 1/4's old tenth: 1/4 116..121, 1/4D 122..127; a click steps to a division's middle (`fx_delay_at`). A saved time at 122..127 (1/4 then) loads as 121, still 1/4 — the tracks' slots, the sends', Master FX, their locks and MOD lanes, the user presets and kits (`project.c dl_old`). `dsp_hash`: one case moves (a 1/4 at 120 BPM the old line halved) | **landed 2026-11-30** (`672475df`) | The division list *is* the delay's saved meaning and its memory: `efx_need` asks by the time at the tempo, and landing 2's converter carries this remap as well as the pick's namespace — one version move, two migrations (§*What this round changes for landing 2*) |
| `49dc1ef` (inside landing 2) | A delay takes the memory its time needs, not always its longest line (24): at 120 BPM the default delay 13 (`efx_delay_blocks`, never fewer than it holds; its lines' length from its blocks). Turned longer: a run for it, its wet fades to dry over 4 blocks (`EFX_GROW`), the dry held at its mix's level through the fade and the clear (`EFX_GROWN`: no swell). No run: it keeps what it has and plays its time halved, the knob saying "1/4 max", and turning past it says CAPPED AT 1/8 and FREE AN FX (memory) or SLOW TEMPO. A dip holds an effect's knobs and its delay's times where they were. The SEL list offers the delay where its default time fits. `slew_test`: every place's delay steps within limits; `dsp_hash`: insert echo 0/1 and dub chord move (with full-size delays: identical) | **landed 2026-11-30**, as landing 2's `efx_need` for a delay (`5e4e5c97`, the sends at `4a8adae4`) | This is the pool's admission rule for the one effect whose memory follows the tempo, and it is where the "no memory" wording comes from. The pool's arithmetic is the build's, and the build holds 66 blocks, not 80 — a track's 1/4 delay beside the default send pair is 2 short |
| `1482b9e` | The reverb's TYPE row says what it passes: a turn that passes a type with no memory there says **NO MEMORY** and the first one that fits; a turn with nothing further that fits says so instead of doing nothing ("NO MEMORY PSX HALL") | **landed 2026-11-30**, as landing 2's page convention (the slot page, `ff55ff12` and Task 9's fixes) | The slot page's list is the catalog filtered by what fits; this is that convention already solved, including what to say when nothing fits |
| `b8ddf01` (its page part) | A large-type slot page's "not playing: memory full" moved onto the effect's line, its foot having no room in large type's band | **landed 2026-11-30**, as landing 2's page constraint (the notice on the effect's line; the string is "not playing: no memory", the page's width) | The same page and the same string; our layout audit finds it if the line moves to the foot |

### Fixes taken on their own

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `babeffb` | The shaker on time and in its place: its shake's back restarted the fade-in from zero ~38 ms after the hit (a dip at 30 ms, a second hump -6 dB under the first: a flam in sixteenths), and its narrow 2.9 kHz band let lows and mids through. Now a differenced noise (no DC) through a broad band (3.2 .. 9.7 kHz), the swell 0.5 .. 15 ms, and a second grain ~10 dB under it on top of what sounds, never a gap. Every project's shaker changes; five `dsp_hash` cases move | **taken, in `main` 2026-11-29** (image 556,544 B; builds `41116AE6` warm and `02DD3BC5` clean — the id hashes generated files, `build.py:1935-1953`, and the store probe is written after it, `:1391`: a build-system fix of its own, not this sync's) | We carry the same drumline and the same shaker (`drumline.c` `DM_NAME`), so the defect is here: a flam in sixteenths, and a band that keeps the lows |
| `0533455` | The reverb's console types are named **PSX** (PSX room … PSX one echo), and the value texts' buffers 12 -> 16 bytes because "PSX space echo" overran `list_slot_row`'s (the stack check stopped `pages.xy`) | **taken, in `main` 2026-11-29** (build `4252D435`, image 556,400 B) | Our names are upstream's old ones ("room", "studio S", … `fx.c:52`) and would become the same three-word strings: the overrun is a hazard here, not a naming taste. The rename is ours to take with it: the SPU modes are the PlayStation's, and the page has to say so |
| `e8292bc` | The keys on time: the main loop read the keys between screen frames, so a heavy frame held a key's note back (live recording on Steps "unusable"); a 1 kHz tick (`APP_TICK`) now reads the keys and plays the note as it goes down, the main loop predicting what each key would play and taking the tick's note back if it routes elsewhere (`tk_predict`, `tk_take`, `tk_settle`); the command queue has two writers, `cq_put` under `plat_lock`. +908 B of flash; 50 of 93 scenarios' presses played by the tick | **taken, in `main` 2026-12-01** (`1df9c40f`, `67f38891`, `41513478`, `b931dc32`; build `D5BFFF40`: image 582,056 B, free SRAM 8,248 B; +788 B, 88 B; 76 presses in 28 of 128 scenarios played by the tick) | The defect is in our loop the same way (the same ancestor), and it is a playing defect, not a capability. It is not landing 2's work: it touches the key path, the render's queue and a new interrupt, so it lands alone, with its own device run. Its `p == P_MOD` test was dropped then (no MOD; the keys-on-time design's table); **in with landing 6** (2026-12-05, S17) |

### `base/` — taken with the container's version move

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `86c494f` | A backup restore accepts an app's **older** versions (`APP_BACKUP_VERSION_MIN`): an older image holds the list's first objects, as many as its count says, the rest restore as none (a zero-length copy, which `st_load` reads as absent — it does not erase the older ones), and the app reads them as it would anyway. Both the A/B pairs' staging and the pool's rewrite, and the host's `sim_restore_image` | **taken, and a precondition of landing 2** | Landing 2 moves `CT_VERSION` to 2, so the app's `APP_BACKUP_VERSION` (2 today, and it *refuses* version 1 outright) must move to 3 while v2 images keep restoring — otherwise every backup taken before the landing stops working. This is that machinery, upstream's and tested |
| `5905582`, `faa386f` | The installer's backup page restores the versions the firmware does (`APP_BACKUP_VERSION_MIN` read by `make_site.py`), and a section a firmware cannot take is left out with a note rather than the whole file refused | **taken with the above** | The page and the firmware have to agree on which versions restore; the section-left-out rule is what keeps a pre-0.19-style bank from failing a whole restore |
| `e4863fa` | `LICENSING`/`DESIGN`: a GPL firmware may use all of fm1-base (MPL-2.0 §3.3); linking JieLi's libraries is what needs the GPL-3.0 §7 permission | **taken** | Doc only, and it is the vendored tree's own text |

**Landed 2026-11-29** (`base/device/backup.c`, `base/host/plat_host.c`, `base/web/backup/index.html`,
`base/tools/make_site.py`, `base/tests/backup_page_test.mjs`, `base/DESIGN.md`, `base/LICENSING.md`); the three
patches applied clean, our replay deltas untouched. It is **inert here until landing 2 sets
`APP_BACKUP_VERSION_MIN`**: the default is the app's own version, so version 1 is still refused as `app/app.h:93` says.
Landing 2 raises `APP_BACKUP_VERSION` to 3 and sets `MIN` 2, so a version 2 image (container version 1) restores and
the converter then reads it — which is the whole reason this lands before it. Verified: the base suite's `backup`,
`backup-pool`, `backup-appbuf`, `backup-tool` and `backup-page` pass, `make test` passes, `make check` passes.

### The programme's later landings (not this round)

| Sha | What upstream did | Where it goes |
|---|---|---|
| `1fb8d33` | The reverb's **lush S** (Dattorro's tank at x0.25 .. x0.6 of his lengths, pre-delay 2 .. 12 ms): 11 blocks of the pool, the plate's 12, lush 26; the thirteenth mode, last | Landing 4's rows (a new DSP row with its `need()`); `dsp_hash`'s three new fx cases with it |
| `e1bbf4e`, `53e6af0` | lush S as the **default** reverb (a new project's FX II, and a reverb picked in a slot, where its memory is there, else the plate), and the TYPE row in its own order (`RV_ORDER`, lush S first, the plate last, the saved numbers unchanged) | Landing 4, and the default change is an audible decision for the owner there — not slipped into landing 2's conversion |
| `c847792`, `d16ef2e`, `f956e9e` | **Ported by landing 5a** (2026-12-04, section "Landing 5a" below). CLIP renamed **PUSH** (the knob says what it does), CLIP's drive gliding (~10 ms) and a new master taking its first value at once, and Master EQ showing CLIP (the drive up from the bottom, how deep the peaks go hanging from the top, `master_clip_depth`, `MASTER_BYTES` 1272 -> 1280 on the host) | Landing 5: the master's CLIP/PUSH with its glide and its column. The glide is landing 2's machinery applied to the master's slot, which is why 5 comes after it |
| `4c43de6`, `6a2dd6f`, `30032b4` | Two per-voice **mod envelopes** (each voice runs its own: ATTACK, DECAY, SUSTAIN, AMOUNT with a SEL TARGET over the engine's parameters, RELEASE, LOOP), lockable, the MOD track moving them, MOD VIEW drawing them; project format 36, presets 20 (`user_preset_t` me: 93 bytes, 32 an object); the MOD track's LEARN rows saying "by turning" | Landing 6, **with MOD, on one target table**: its SEL TARGET list is the table MOD's lanes need, and both touch `voice_chunk`; apart, 6 writes the table twice. **Ported 2026-12-05 as landing 6b** (after MOD, split from it: the target table the walk checks, [section below](#landing-6b-the-mod-envelopes-upstreams-at-c45306c-2026-12-05)) |

### Candidates the programme does not carry yet

- **64 user presets and preset packs** (taken 2026-12-18: landing 4 of 90, below): `b471084` (presets format 19, 32 an object, `OBJ_UP0`/`OBJ_UP1`, 64 x 13 B in
  RAM instead of the 16 whole presets, +720 B of flash), `3257221` (`USER_PUT`: a pack as a `.syx`, any format this
  build loads made one now), `910bb38` (level-fit against the factory pads), `b7a147e`, and the tools
  (`loom_presets.py`, `juno_import.py`, `prophet_import.py`, `2486ee3`, `b8972fb`, `e0ff77d`). We hold
  `NUSER_PRESETS 16` (`app.h:159`). A real capability gap, and not in the programme's four kinds yet: propose it as a
  landing of its own (its own store objects, and it is what makes `APP_BACKUP_VERSION_MIN` pay).
- **The version on Setup** (`d698b19`, `d82f7ec`): the app's version said on a page and in the screen reader. Small, and
  useful at exactly the moment we start moving container versions.
- **The web pages and their tools** (`1ca4188`, `abc9e89`, `76e2070`, `fae95eb`, `c9b9712`, `d61f896`, `2a8f54a`,
  `ba55c4c`): LOOM's site, its preset and sample pages, its manuals. Ours has its own page
  (`app/web/emu`) and its own manual; nothing here is a fix we share.

### Not ours, with the reason

- **The sample bank and wavetables** (`fae95eb`, `b5d0fec`, `c9b9712`'s backup import, `bcc52b5`'s bank note): RESON-8
  removed the user sample bank (the programme's out-of-scope list), so there is no bank to write, list or back up.
- **Engines we do not have**: tartan (`fd58843`, `cc52555`), jacquard (`e81110b`), knit (`7501901`), cane
  (`fdd1379`), rayon. Their fixes are real and belong to upstream's instruments;
  a port would be a new engine, which is not this programme.
- **The live mirror and its demo build** (`a1f509a`, `9294c39`, `de62478`): a demo tool we do not carry, and it costs
  10 KB of code and an effects block.
- **The release toolchain and builders** (`c8270c5`, `b8ddf01`'s gcc half, `50a0f3a`'s pragma): upstream now builds
  releases on the open pi32v2 LLVM; we build on ours by the owner's decision (2026-11-29), so neither the GitHub
  builder nor its gcc trial is ours to carry, and `me_chunk` (the pragma's file) does not exist here.
- **Their splash, test runner and housekeeping** (`310a544` the boot screen in the default theme, `11c759a` the
  runner's failure order, `566a0d8` video tools, `4943354` gitignore): ours are ours.

**`babeffb`, as it landed here:** the patch applied clean to `app/dsp/drumline.c` (our `start` case was upstream's
pre-image line for line, and `v->a` — the shared scratch a tamb voice already used — holds the last noise sample). The
kit's shaker defaults are unchanged, as upstream's are. `dsp_hash`: **5 of 603 cases moved and no other case did**
(`drum shaker 0..4`), which is the designed change and is recorded in `tests/host/dsp_hash.sh`'s history; `drumline`
passes, and of the 121 scenarios' WAVs **120 are identical — only `demo_cmds` changed**, which sets `d3.model shaker`.
The scope is narrower than "every project's shaker": what changes is **every hit using `DM_SHAKER`**, and key 9 of a
kit is a role, not a model — Harbor's Burlap, Mirrorball's Sequin, Dust's Linen and Whale's Velvet put `x noise` there
(`tools/gen_kits.py:205-225`) and their renders are byte-identical. One knock-on worth knowing: in a mixed kit the
shaker's shorter life can change **which voice slot** a later hit gets, and a slot carries its own RNG, so a clap's
first-block peak can move without the clap changing (`0.319 -> 0.196` in a repro); no stock kit does this. Not
installed: the ceiling is the owner's ear on the model, key 9 of the default kit included. **Accepted by ear
**: the two renders of one sixteenth pattern (`build/listen/shaker16-old.wav` against
`-new.wav`) -- the old hit flammed its own return, 15 dB louder 50 ms after the hit and 22 dB at 100 ms; the new
one is a single grain with the second laid on top. The unit it is installed on (build `65695C47`) has not
reported the kit/`.spare` check back yet.

The numbers that are **upstream's** (the row above quotes `babeffb`): the old `-6 dB` band `0.1 .. 3.7 kHz` and the
return's `~10 dB`. Our own reading, from the reviewer's measurements on the default kit's WAVs: key 9's peak `-9.4 ->
-6.2 dBFS`, its RMS `-24.3 -> -24.1 dBFS`, its voice ending `0.18 -> 0.15 s`, and a 5 ms sliding RMS peak after the
hit `-4.0 -> -8.7 dB` under the first (`-4.9 -> -22.7 dB` at 50 ms). Not a device listening result.

**`0533455`, as it landed here:** `RV_NAME`'s nine console modes renamed (`fx.c`, "PSX room" … "PSX one echo"), our
value-text buffers were already 16 bytes where upstream's were 12 (`num[16]` in the knob and list-row text), the manual's
reverb section rewritten to the names, and the host takes either form — "space echo" or "PSX space echo" — because the
scenarios and scripts were written with the short one. Where it differs from upstream's commit: their rename also
followed a `pages.xy` stack check and the manual's "why the largest are not offered while two delays hold the memory",
which is the pool's story and belongs to landing 2, so that sentence is not in our manual. `tests/host/fx_test.c`'s picks
table and `tests/fixtures/dsp_hash.ref` were updated: **27 cases renamed, 0 values moved** (checked key by key before
saving the reference), and `make test`, `make check` and `make build` pass.

### What this round changes for landing 2

0. **Two of the four land *inside* landing 2, not before it.** `22b7acd`'s line growth is +44,800 B (the pair at
   22,400 int16 a side where it is 11,200 today) against 23,216 B of free SRAM: it cannot land on its own, and it does
   not need to — the pool it needs is landing 2's. Its TIME table could land alone, but its migration (a saved 122..127
   becomes 121) needs a container version move, and landing 2 is making one; two moves would be two migrations. So
   `22b7acd` and `49dc1ef` are landing 2's delay work and its conversion, and only the `base/` sync (in, 2026-11-29)
   and the two fixes below land ahead of it.
1. **The converter carries two migrations, not one.** The FX pick's namespace (old `1` = delay, catalog `1` = drive)
   and the delay's TIME (`22b7acd`: a saved 122..127 becomes 121) both live in the same container move to version 2.
2. **The pool's arithmetic is at 60 BPM.** A delay's memory follows its time at the tempo (`49dc1ef`), so the worst
   case is a 1/4 at 60 BPM, which is the 46 blocks the 80-block plan assumes. The knob's "1/4 max", "CAPPED AT 1/8,
   FREE AN FX" and the `slew_test` delay rows are landing 2's own tests.
3. **The backup path has to move with the container.** `APP_BACKUP_VERSION` 3 with v2 restoring, on fm1-base's
   `APP_BACKUP_VERSION_MIN` (`86c494f`, `5905582`), taken into `base/` before landing 2 ships.
4. **Its page conventions are already solved upstream**: NO MEMORY with the first that fits (`1482b9e`), and the
   large-type slot line on the effect's line (`b8ddf01`).

**As it landed (2026-11-30).** `22b7acd`'s line, its eleven times and the 1/4D (with `DL_WARP`) are `672475df`; a
delay's memory by its time is the catalog's `efx_need` and the sends' slots (`5e4e5c97`, `4a8adae4`); `1482b9e`'s and
`b8ddf01`'s page conventions are the one slot page (`ff55ff12` and Task 9's fixes). The pool is the build's **66
blocks** (135,168 B of the 341,080 B `.pool`), not the 80 the design sized: a new project's default send pair holds 45,
leaving 21 free (32 %), and a track's 1/4 delay (23) beside them is 2 blocks short — so the design's fallback sentence
ships (the sends hold the longest pair; a track's two slots cannot), and `8b5d76e`'s stack cut is the named lever if a
project hits the refusal. The converter is one container move to version 2 with two migrations, keyed on `CT_SLOT`'s
absence and tested from a true v1 fixture written by `93ce0410`; `APP_BACKUP_VERSION` 3 with the minimum 2 keeps a
pre-landing image restorable. The landing's record is [56](../reson8/56-effects-list.md).

## Round 2026-11-30: the three upstreams, after landing 2

Ranges read: LOOM `c9b9712..b1104344` (**12 commits**), fm1-base `faa386f..0a31f39f` (**28**), felucca-bsp
`fdd709f..14692402` (**5**). **Reviewed to** moved to those three heads in this commit; **Ported to** moved for what
landed — LOOM `e3a4e30`, `1cd78b6`, fm1-base `97bb325`, `b90ad47`, `4f80239`. The owner's rule applied again — **take the
fixes, skip the features** — and this range's features are the capability programme's, so they are rows here and
landings in [53](../reson8/53-upstream-capability-programme.md), not ports.

Landing 2 was finished and installed the same day, so the 2026-11-29 round's last owed port, **`e8292bc`** (the keys on
time), is now due as its own landing (below, "What is left").

### LOOM — 12 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `e3a4e30` | Diatonic follow snaps to the scale at degree 0 too (#49): `brain_shift` returned the note unchanged at degree 0 before the diatonic branch, so a track following the conductor diatonically played outside the scale until the chord moved (C# stayed C# in C major) | **taken, in `main` 2026-11-30** | The same branch and the same defect here: a routed track played a wrong note until the conductor moved. Diatonic now always goes through `scale_step`; transpose at degree 0 still leaves the note. `app/seq/seq.c` (6 lines) and `tests/host/seq_test.c` (4); `ONLY=seq` passes, `dsp_hash` 603 cases 0 differ (nothing renders differently) |
| `1cd78b6` | CCs for the LFO's speed and the inserts' mixes (#37): CC 76 the LFO's speed (GM2's vibrato rate; on a pump, its source), CC 94 / 95 Insert 1's and Insert 2's mix, in and out | **taken, adapted, in `main` 2026-11-30** | Neither was taken on any channel here either, and both are knobs this tree has. Adapted to our map: upstream's `TP_S1MIX` is our `TP_CMIX` (Insert 1 is this tree's character stage, its four params read where they are) and its `TP_S2MIX` is `TP_I2MIX`, which is past `TP_DRUM0`, so the map names it by a mark (`CC_S2MIX`) as the kit's sends are. `app/midicc.c`, `docs/MANUAL.md`, `tests/scenarios/midicc.xy` (+32 B of flash). The scenario's own checks: 76 sets a synth's speed and leaves a kit's; 94 / 95 set both; a hand turn on Insert 1 / Insert 2 sends 94 / 95 — and the Insert 2 page's mix starts at 0 (a dry slot), so the scenario sets one first, because a turn down from 0 changes nothing and sends nothing |
| `8f2ca68`, `74f6467`, `3299948` | Three `base ->` mirrors (`97bb325`; `b90ad47` + `4f80239`; `4a2b9fa`'s fm1-base part) | **taken once, in `base/`** | Their content is the fm1-base range below; the panel-clock part is skipped there |
| `fdd5480` | The stolen voice's attack: a note that steals a sounding voice attacks at once at full gain. Before, it faded in over 15 ms *after* the old note's 15 ms fade-out, so with long releases every note past a track's sixth (or the pool's sixteenth) came in late and soft | **not taken with this round: an audible change, the owner's ear first** | The same shape is here: `voice_steal`'s fade-out is 15 ms from full level and the incoming note's fade-in 15 ms from zero (`app/dsp/synth.c`); upstream's is a 6 ms fade-out from full (at least 1.5 ms from a quieter tail) and the new note's own envelope rising from 0 as a free voice's. `dsp_hash` moves **by design** (every steal case; upstream's simulator reads the 7th note's peak at 3–6 ms against 20–40). Handed to the owner as one question, with the moved set written down when it is answered |
| `31b77b2` | USB serial on (`usb_serial = true`), so Windows binds the 10-channel audio to this configuration rather than a driver it kept from an earlier firmware | **already ours** | `app/fm1.toml:9`, since 2026-11-20; the 220 B were paid then |
| `c45306c`, `e50c0d0` | Mod env: RELEASE on the knobs, SUSTAIN on SEL, RELEASE default 64 as DECAY's (the release sat on the SEL list at 40, shorter than decay's 64, so a long decay with sustain 0 dropped to 0 at the note's end), and the presets lib's copy of the default | **ported with landing 6b** (2026-12-05) | Was: this tree has no mod envelopes yet (`4c43de6` is landing 6's band), so the knob order and the default are decided with them. Upstream's reason holds there unchanged: the release is the time a player reaches for, and sustain (0 at first, one factory preset of seven at 127) is the rarer one |
| `b110434`, `69946d6`, `ab99884` | The LOOM site: its accessibility pass (the presets lists, the manual's tables, the live mirror's port), its black-and-white palette, and the export page's stems (#42 — `app/web/emu/page.html`, `web.c`'s `loom_x_tap_block`, nine mono WAVs from the USB input's taps) | **n/a** | The site and the browser export page are upstream's own. This tree's page is `app/web/emu/index.html` (the emulator) and it has no export. Revisit if this tree ever renders stems in the browser: the taps it would read are `engine.c`'s `TRK_TAP`, which we have, and `usb_audio_channels = 10` is exactly them |

### fm1-base — 28 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `97bb325` | **Restore: the question's three ways out told apart.** `rs_ask` returned 0 for HOME, for the app starting to play at the question (MIDI start) and for 60 s with nothing pressed, and the host heard `RS_E_NO` for all three — a restore declined "at once" and "after ~10 s" with nothing touched could not be told apart | **taken, in `main` 2026-11-30** | The exact failure hit on unit 1 the previous session: `not restored: answered no on the FM-1. Nothing changed.` for a question nobody answered. Now `RS_ASK_HOME` / `RS_ASK_PLAYING` / `RS_ASK_TIMEOUT`, told to the host as `RS_E_NO` / `RS_E_PLAYING` / `RS_E_TIMEOUT` (13); the tool and the page say which, and the FM-1's screen says NOTHING CHANGED for the minute as for HOME. Kept: our `APP_BACKUP_VERSION` 3 / `MIN` 2, and the simulator's path (the host has no question to answer — `plat_host.c` restores directly — so there was nothing to mirror) |
| `b90ad47`, `4f80239` | **Restore with a pooled store: everything staged before the question, nothing fetched after SEL.** A pooled app's restore erased the backed-up objects after SEL and then fetched the image again to write them, so a host that dropped the FM-1 then left it waiting and the projects erased with none of the backup written (a tester's Windows and Android at 95 %, reproduced with the page closed at the question). Now each pooled object is staged before the question into a pool sector no current copy holds, its sector in the journal record (`RS_DROP` for an object the backup holds empty); after SEL the record, the headers and then the objects' other copies are erased, all from the flash; a power cut is finished at the next boot as an A/B commit is. Only a pool with no room (`rs_late`) takes the old way. `4f80239` is its `-Werror=type-limits` fix (`RS_COPY_BAD`) | **taken, in `main` 2026-11-30** | This tree builds `APP_STORE_POOL` (42 sectors, the eight projects), so the window was live here: a restore cut after SEL erased the projects and wrote none of the backup. Adapted: upstream's `rs_taken` is a 32-bit mask with an assert at 32 sectors and this tree's pool is 42, so the mask is 64 bits and the shift casts (`(uint64_t)1u << i`; a 32-bit shift of 41 is undefined) — that is the round's 8 B of SRAM. The tests came with it, and one of them is the new behaviour itself: `backup-pool`'s "the host gone right after SEL: restored all the same, from the staged copies", `backup-noroom` (new) for `rs_late`'s old way, `backup-appbuf`'s refusal to program straight from the app's buffer |
| `9272e82`, `4a2b9fa` | The newer FM-1s' panel: M-VAVE's own ST7789V setup on by default (`lcd_panel`, its sequence in its firmware's order), the newer panels (flash JEDEC `0xB36014`) at 12 MHz — and then, in `4a2b9fa`, back to the fast clock by default with `fm1.toml lcd_slow_newer` for a panel that shows noise | **skipped: a platform change, pending a device check** | It turns `lcd_panel` on by default (this tree sets neither key, so it runs the old init), reorders the whole `LCD_SEQ` and adds a per-unit clock branch: a visible change on both units that has to be looked at on the panels they have. The newer-panel half matters only on a unit whose flash reads `0xB36014`, and nothing here says either unit does. Revisit when a unit's panel shows the symptom (washed-out colours, no reds, or a blank screen without the setup), or when a newer FM-1 joins the two here — then read the JEDEC id on each unit first and take `9272e82` + `4a2b9fa` together. Owner, 2026-12-06: both units are older FM-1s, so the check is not run |
| `38511d0` | The mirror: a frame waits for the link up to 150 ms before it is dropped (the ring full dropped the rect and an app without `APP_REDRAW` never sent it again, so a viewer kept torn blocks), and `APP_MIRROR_ROW`, dirty rows from the app's framebuffer (#93) | **skipped: the mirror is not ours** | No app here mirrors its screen: `app/fm1.toml` has no mirror setting, and the live mirror was put out of scope by the 2026-11-29 round (`a1f509a`, `9294c39`: a demo tool we do not carry, ~10 KB of code and an effects block). Revisit with a mirror app; the wait and the row hook are then two lines in `lcd_blit` |
| `d35b932`, `7f2ebca`, `8ad4f7a`, `7641639`, `c51f758`, `239671f`, `cab98a3`, `02826ac`, `fd091ff`, `7500478`, `983adf6`, `db2618d` | **The USB audio band**: the input on the computer's clock, in 24-bit, with the app filling 2/4/8 channels (`APP_USB_CAPTURE`); the output asynchronous and in 24-bit; the input and output as two named devices; the rings lent by the app; and the computer's audio as the app's own input (`APP_USB_PLAY`, `APP_USB_ROUTE`, `plat_usb_audio_play`, `plat_usb_audio_route`) instead of mixed at MASTER; with the simulator's WAV recording and playing and the tests | **skipped here; the programme's, as a new band** ([53](../reson8/53-upstream-capability-programme.md) §"What is wanted"), **except the lend's hooks, taken 2026-12-01 for AUDIO TO** (`cab98a3` introduced `usb_audio_mem`): `fm1.toml usb_audio_mem = "app"` (`tools/build.py`), `FM1B_UAC_MEM` (`device/unity.c`), and `plat_usb_audio_mem_bytes`, `plat_usb_audio_mem`, `plat_usb_audio_stats` with `APP_USB_STATS` (`include/plat.h`, `device/plat_fm1.c`, `host/plat_host.c`) so the app can lend the input's ring; the rest of the band is not wanted | Nothing else is enabled today: our `app/fm1.toml` has `usb_audio_in = true`, `usb_audio_out = false`, `usb_audio_channels = 10`, so the recording side exists and the playing side and the route do not. The BSP half is vendored already (`base/bsp/chip/usb.c`'s `FELUCCA_UAC_OUT`, `uac_play_take`, async, 24-bit, split, names — the 2026-11-24 round, all off), so the work is the base's hooks, the app's mix of the computer's audio and a page to choose it: its own landing, not a port |
| `01c74c5`, `60a5be0` | Windows: the USB serial mixes in a digest of the USB audio configuration (so a changed descriptor is a new device), and `build.py` notes a USB audio option on without `usb_serial = true` | **skipped: it changes this unit's USB identity, so it belongs with the band's landing** | The digest is mixed in when any `usb_audio_*` option is off its default, and ours are: `usb_audio_out = false` (the default is true) and `usb_audio_channels = 10` (the default is 2). Taking it moves the serial once, so macOS and Windows both see a new device and the old per-port entry is left to delete — a cost to pay when the band lands and the configuration settles, not ahead of it |
| `d03b6b5`, `4b20c2a`, `9cf3aaa` | Raw packets from the hosted USB device for the app (`plat_usb_host_raw`, `plat_usb_host_rx`), off by default; and the BSP's `usb_host_raw` with the simulator leaving out the CIN-0 padding | **skipped: no caller** | This tree's USB host is MIDI only (`usb_host = true`), and an app that speaks to a device itself does not exist here. Revisit if a controller's editor or a class the host does not speak arrives — then the BSP's four commits (`bf0f8ec`, `7cb0ad4`, `c9dbcda`, `7a9d4da`), these three and the base's `APP_USB_HOST_RAW` hook land together |
| `afc4213` | The build image's newer digest, so the supply-chain scan passes | **n/a** | This tree builds natively with no container (`AGENTS.md`), and the scan is upstream's CI |
| `44d2138`, `e43a009` | A `setup-uv` bump and its Dependabot merge | **merge/n/a** | This tree's `uv` use is `--no-project` and `uv.lock` is upstream's whole |
| `b7e6c79` | The merge of #84 | **merge** | Resolved by the rows above |
| `0a31f39` | `live.html`: the port list has a name for screen readers (axe select-name) | **n/a** | The live mirror's page, which this tree does not carry (`38511d0`'s row) |

### felucca-bsp — 5 commits

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `bf0f8ec`, `7cb0ad4`, `c9dbcda`, `7a9d4da` | **Raw input for an application that speaks to the device itself** (`usb_host_raw`, `usb_host_rx`): every packet, padding left out, ring back-pressure, the ring emptied when switching on (a packet the poll took in between was dropped), the slot given back after reading, `docs/USB_HOST.md`, and its test. Off by default | **skipped: no caller** | The feature's other half is fm1-base's `plat_usb_host_raw`, skipped above for the same reason: this tree's USB host speaks MIDI and nothing here wants a device's raw packets. Revisit with that row |
| `1469240` | `README`: Burger Studio in the list of firmware (fm1-base#89) | **n/a** | Upstream's own README; the vendored `base/bsp` README moves with a re-vendor |

### What the round cost and passed

`make build`: **image 578,948 B of 581,564** (577,936 at HEAD: **+1,012 B**), free SRAM **8,472 B** (8,480: **−8 B**,
288 → 280 above the 8,192 B gate), RAM code 30,560 B, `.data+.bss` 95,020 B, pool 341,080 B; build `C7398B50`. Measured
per half: the `base/` pair **+980 B** of image and **−8 B** of SRAM (the widened `rs_taken`), the two app ports **+32 B**
(`1cd78b6`'s three map rows and its branch; `e3a4e30` is a reorder, 0 B). `dsp_hash`: **603 cases, 0 differ or are gone,
0 new** — nothing in the round renders differently. `make test`: every unit, the platform and every scenario
(`midicc` extended with both directions of the three CCs). `make test-base`: **119 targets, 0 failures** — the round's
new one is `backup-noroom` (the pool with no room to stage, `rs_late`'s old way), and `backup`, `backup-pool`,
`backup-appbuf`, `backup-old`, `backup-tool` and `backup-page` all pass with the question's three codes and the staged
restore. `make check` passes.

### The review, and the unit

Three `crosscheck` passes, split by concern (the gpt lane filters diffs this size and the Claude lane is out of
weekly quota until Dec 1, 20:00 Asia/Taipei): the `base/` restore path, the two app ports, and the round's own text.

**One finding was a misread, and running it is what settled it.** The app pass reported a P0 — that `cc_to` divides by
`hi - lo`, so CC 76 on a track whose LFO is off (every new track) divides by zero. `app/midicc.c`'s `cc_to` divides by
the constant 127; the reviewer transposed `cc_from`'s guarded expression. A probe scenario sent CC 76 with
`ltype 0` on the host: no fault. **The probe did find a real defect of the same shape**, which is fixed
(`58f236ca`): `tp_info_par` reports the LFO's speed and amount as `"-"` with a 0..0 range while the LFO is off, so
the CC stored **0** into the track's LFO speed — heard later, when the LFO was turned on, as the slowest setting. It
is one guard in `cc_par` and it covers every mapped CC (CC 1 had the same hole); `midicc.xy` pins both directions, and
its older `expect par2.26 0` (CC 1 writing 0 with the LFO off) is corrected to the untouched 64 — nothing a player
asked for is lost, because turning the LFO's type on resets a knob whose meaning changes anyway.

**The unit found the other two, and neither was a reviewer's** (owner's reports, after the restore below).

*HOME at the question turned the page.* Pressing HOME to decline answered "no" and then, **on release, turned Arrange
into Song**. Two causes, one shape — the buttons had no single owner: `ui_init` memsets the input state, so a button
still held when the screen started again was a fresh press to the next frame; and the question read the port with its
own edge detector, so the app never knew the press had been taken and acted on its release. The fix is one rule in one
place: **a screen that starts again takes what is held as already used** (`ui_init` seeds `ui.btn`/`ui.btn_used` from
`plat_buttons()`), which every caller of `app_ui_init` gets — boot, a restore, an update that did not happen, a resource
write. `tools/lint_input_owners.py` (`make lint`) then makes a new reader of the port a decision rather than something
nobody saw: it names the five files that may read `plat_buttons()` with what each does, and fails on any other, saying
what failed, when (this round's defect) and what to do; checked by planting a read in `app/pages.c`.

*A declined restore landed on Arrange, and its box stayed under the page.* The round first answered these by keeping
the page on a decline (`RS_BEGUN` / `RS_BEGUN_RELOADED`, and a hook that re-baselined the input and repainted the
screen), which cost ~45 lines across `backup.c`, `main_fm1.c`, `unity.c`, `app.h`, `app.c` and `plat.h` — and the
second report existed only because the first fix skipped `app_ui_init`'s `ui_clear`. **Reverted on the owner's call
(2026-11-30): "restoring is a special thing anyway"** — the question ends with the app's screen starting again whatever
the answer, so a restore ends on the first page, declined or not, one code path, and that one call is also what clears
the question's box and re-baselines the input. The decision is written where a reader would look for it: `main_fm1.c`'s
restore arm (with "do not fix this back"), `restore_rx`'s `*begun` contract, `rs_ask`'s header comment, `ui_init`'s
guard, and `docs/MANUAL.md`'s Backup paragraph. Verified on unit 1: HOME at the question left the screen on Arrange
rather than Song (twice on `65E1B1D6`, the build that had only this rule), and again on `C2836003` from GLO's Mix page
(the unit table below). `392FD59F` was the build that kept the page — it was never installed, its package is deleted, and
its name appears below only as the thing reverted.

**The `base/` pass's P1 stands, and the claim is corrected rather than the code**: staging needs one free sector per
non-empty object, and "free" means "holds no current copy", so a pool of N sectors holding k objects can stage N - k.
This tree's pool is 42 sectors with up to 56 objects, so a store holding more than about 21 objects (roughly three
project slots) falls back to `rs_late` — the old erase-then-fetch way, and the window the commit was taken to close.
Unit 1's store holds 18, so the staged path is what ran. The doc block now states the precondition, and the fallback's
fix (write each object before erasing anything, which `st_save`'s ladder can place because each save frees the written
object's own previous copy) is [the to-do](../reson8/TODO.md)'s own item with its test. The pass's P2s are answered:
`RS_POOL_ROOM` is asserted against the pool, `RS_ASK_HOME` is a named case, and a declined restore is no longer
claimed to be "nothing changed" at the flash level (it leaves staged sectors behind, header-less, for the next save).

**The fallback's fix (2026-12-09, a local change to `base/device/backup.c`):** `rs_rewrite` no longer erases ahead.
It drops only the pooled objects the backup holds empty, first (their new state, and the room the rest need when the
store and the backup together hold more objects than the pool), then saves each object as it is fetched; each save
frees that object's own previous copy for the next, so a cut leaves every object old or new, whole. The drops go first
rather than last because a store of slots 15..54 and a backup of 0..29 (56 objects, 42 sectors) runs out of room
otherwise. One window stays: a pool whose every sector is a current copy has no room for any save, so there
(`rs_save`) an object's own copy is erased before its new one is written, and a cut loses that one object until the
restore is run again. `RS_POOL_ROOM` went with the test that needed it: `backup-noroom` and `backup-appbuf-noroom` now
run the shipped geometry (42 sectors, 56 pooled objects backed up, a store too full to stage) and cut at each
write of three restores: a crowded store, store + backup past the pool, a full pool. Against the old `rs_rewrite`
all four of their new checks fail. Image 582,424 → 582,480 B, free SRAM 33,080 B unchanged.

### The unit

`make flash PORT="LOOM-8 FM-1"` three times, each after `make backup` (the second install's own backup is
`build/backups/20261130T073358`): **`C7398B50`** (the round's four ports), **`65E1B1D6`** (the review's fix wave) and
**`CFAEC811`** (the input seam and the page a declined restore keeps). Boot lines after each, read with
`fm1_remote.py log`: `no crash recorded`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0`,
`clock boot sys 02 mux 000001C1 fix 0`, and the store intact (the screen reader read Arrange, scene 9, tempo 104, T2
PAT 8 before and after).

**The restore path, on the real store** — the check the host cannot make, because its simulator has no question to
answer and no pool to stage into:

| What was done | What it showed |
|---|---|
| `restore` + **SEL** | `done: restored` in 7 s at 4.9 KB/s — one fetch, so **the staged path ran** (a `rs_late` fallback re-fetches the whole image and would have doubled it), and a backup taken straight after is **byte-identical** to the restored file (`sha256 26ff6d2e…` both), so the 42-sector pool's staged commit put back exactly what the backup held |
| `restore` + **HOME** | `not restored: HOME was pressed on the FM-1. Nothing changed.` — its own code, not `answered no`; and the screen came back on **Arrange**, the first page, not on Song — the owner's own observation on `65E1B1D6`, which is the behaviour the revert keeps (`C2836003`) |
| `restore` + nothing for a minute | `not restored: nobody answered on the FM-1 within a minute. Nothing changed.` — the new `RS_E_TIMEOUT` (13), through the real link, three times. On `CFAEC811` (the build that kept the page, since reverted) it came back on Mix and left the question's box under it — the owner's third report; `C2836003` returns to Arrange and clears the screen with the same `app_ui_init` call the HOME row saw |
| a plain HOME tap afterwards | Arrange → Song → Arrange: the rule does not eat real presses |

`C2836003` itself, on the unit (2026-11-30, the build this round leaves): from GLO's Mix page, HOME at the question →
`HOME was pressed`, the screen on **Arrange**, drawn whole; SEL → `restored`, and the project back (Insert 1's mix 100 %
and Insert 2's 0 % again after the CC test moved them, T2's LFO off again), a backup straight after **byte-identical**
to the restored image; nothing for a minute from the LFO page → `nobody answered on the FM-1 within a minute`, the screen
on Arrange; `no crash recorded` and the boot lines as above. **The CCs, from a computer on T2's channel**: 76 → `6.8 Hz`
at 96 and `1/8` at 4 (both directions, on the LFO page); 94 → Insert 1's mix `100 %` → `31 %`; 95 → Insert 2's mix `0 %`
→ `50 %`. What the unit cannot show is the *negative* half of the CC guard — with the LFO off the speed reads "-", and
turning the type on resets its five values (`set_tp`'s TP_LTYPE branch), so a stray CC would leave no trace to read;
that half is `midicc.xy`'s.

What is still owed: **`fdd5480`** (the stolen voice's attack) as the owner's question (`e8292bc`, the keys on time,
landed in `main` 2026-12-01). Nothing else of this round is outstanding.

### What is left

- **`fdd5480` — the stolen voice's attack — is the owner's question**, not a port: see its row above.

## Round 2026-12-01: LOOM's custom slices, two fixes inside it

Ranges read: LOOM `b1104344..6bcf91c` (**59 commits**), fm1-base `0a31f39f..origin/main` (**none**), felucca-bsp
`14692402..origin/main` (**none**). **Reviewed to** moved for LOOM to `6bcf91c` in this commit; **Ported to** moved for
what landed: `c3c3abc`, `5a106c9`'s `seq.c` hunk and `0d0644e`. The owner's rule again: take the fixes, skip the
features. Most of the range is one feature this tree cannot take, custom slices (the sampler's slice points stored,
edited on the samples page and on the FM-1), because the sampler is out of RESON-8 (2026-11-17).

### Taken

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `c3c3abc`, and `5a106c9`'s `seq.c` hunk | **A held key's note always ends, with its MIDI note's off.** Three cases left one on: the conductor's chord moved while a key was held (the off went out for the note the new chord gave, and so did ALL NOTES OFF's, a track change's and a player change's), an engine turned kit with a synth's key down (its release was taken for a drum's and dropped), and another player picked while random's keys were down (only no player's were let go). The sequencer keeps the note each FM-1 key played at its press (`heard[32]`, by note % 32), and its release ends that one. `5a106c9` adds the other direction: a kit's key held as its engine turns synth lets its sound and GM note go | **taken** | The same code was here, line for line (`players_follow_par`, `key_in`, `keys_all_off`). Adapted: `heard`'s comment drops upstream's Slices page (not ours). Tests: four cases in `seq_test.c`'s `midi-out` (the chord moved, let go and by ALL NOTES OFF; synth to kit; kit to synth; random to hold), each failing on the code before and passing after — upstream's own were in its Slices page's key tests, which this tree does not have |
| `0d0644e` | **The line above the knobs names a weave that plays always** ("P1 > woven T2 P5"): a tester's T2, woven by accident with its own empty P5, lost every second bar with nothing on Steps to say why; one kept for the WEAVE track is not named. `trk_pat()` writes "T2 P5" in the six places that did | **taken** | A page following upstream's design, and the same silent failure is possible here: `track_crumb`, `wv_always` and the six sites are ours too. `tests/scenarios/weavelabel.xy` is upstream's, with ALGO picking T2 (our simulator has no `track` command); it failed on the code before. The manual's paragraph without the large-type sentence (no large type here) |

### Skipped

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `ae09914`, `535874c`, `426c817`, `fcff2b9`, `b525bef`, `fb10a6e`, `0e28536`, `f990857`, `ea353fc`, `b418a88`, `a7afcc9`, `64610df`, `b5b5bac`, `e6b229c`, `6c794da`, `1de941a`, `0a99d59`, `a120fd7`, `98f8731`, `8c52cb9`, `4579b87`, `75c2061`, `b2ac355`, `1a3c61d`, `b78683c`, `32b2998`, `968e2a6`, `ae2509b`, `d077073`, `07d550f`, `5a106c9` (the rest) | **Custom slices**: the slice engine's custom choice, a sample's own points (bank entry byte 35), a track's own points as a lock lane (`LANE_CUTS`), their undo, the Slices page, its tests and manual | **n/a** | The slice engine and the sample bank are gone from this tree (the sampler, 2026-11-17). Revisit only if a sampler returns |
| `ea1a18a`, `fbb0833`, `8856bee`, `0341284`, `2260256`, `6d532b3`, `4f8769e`, `5f5e315`, `a5cf9d3`, `29b4b27`, `7f221f6`, `f2c1e52`, `6bcf91c` | The installer and the samples page: a bank that cannot be read is never replaced, slice points on the page, the sample tool's lengths | **n/a** | Upstream's web installer and samples page; this tree's `app/web` is the emulator and the words, and it has no sample bank |
| `72877d1`, `ebc512d` | Sample pictures drawn by one function each (92 B) | **n/a** | The sampler's pictures are not here |
| `1fd59dc`, `1402165` | The export page: a scene as long as its longest track that plays | **n/a** | No `app/render.c` or export page here (the 2026-11-30 round's export row) |
| `26f4fbd` | The live mirror (events mode) removed | **n/a** | Never carried here (the 2026-11-29 round put it out of scope) |
| `74f616d`, `b924389`, `4dbbc8f`, `c964a8d`, `9cd658e` (its font half) | Large type from one face, its letters in the resource region, the conductor's chips by one function, the sweep's findings | **n/a** | Large type is gone from this tree (`gfx_loom.c`: its faces went to the Melodee engines, 2026-11-03), and its layouts are never chosen |
| `f9b381b`, `9cd658e` (its tables half) | **Jacquard's nine wavetables (9,216 B) in the resource region** (`WTB1`): the render reads their address once a chunk (`synth_wt`, set by `res_load` before the second core starts); a 256 B sine/triangle while they are missing; the DSP build keeps them built in, so `dsp_hash` is unchanged | **not ported as is; this tree's own landing, taken our way** (done 2026-12-02 on branch `region-assets`, [64](../reson8/64-region-assets.md)) | Ours is the frames engine's `WT[9][16][256]`, **36,864 B** of image (`build/gen/wavetables.h`), four times upstream's. The region (`0xC1000`, 22 sectors, 90,112 B) carries 43,132 B of instruments, so 46,980 B are free and the tables fit with ~10 KB left. Upstream's shape was the guide: an address read once a chunk (`synth_wt`, latched in `wt_prep`: a fifth adaptation in `frames.h`), the region's check against the generator's (a byte-for-byte test), `dsp_hash` unchanged. **Not taken: the fallback table** (owner: no fallback; a missing or wrongly sized entry gives silence and an empty picture). Ours also moved the builtin piano, the region went to 27 sectors, and the image fell 583,800 → 537,060 B |
| `e4bceb4`, `0a95970` | Merges | **merge** | Resolved by the rows above |

### What the round cost and passed

`make build`: **image 583,800 B** (583,612 at `main`: **+188 B**: `c3c3abc` +144, `0d0644e` +44), free SRAM **38,376 B**
(38,408: **−32 B**, `heard[32]`); build `D027CEDB`. `dsp_hash`: **603 cases, 0 differ or are gone, 0 new**. `make test`
passes (the `seq` suite's four new cases, `scenario-weavelabel`), `make test-base` 119 targets, `make check` passes.

## Round 2026-12-03: LOOM's v0.22 — the copy review, the manual, diatonic as played

Ranges read: LOOM `6bcf91c..fa088b9` (**8 commits**, tagged `v0.22`/`v0.22.1`), fm1-base `0a31f39f..origin/main`
(**none**), felucca-bsp `14692402..origin/main` (**none**). **Reviewed to** and **Ported to** moved for LOOM in this
branch (`sync-2026-12-03`). The owner put this round ahead of the programme's remaining landings (5, 6, 6b, 7), which
keep their design and order in [53](../reson8/53-upstream-capability-programme.md); no spec or plan (a sync round).

### Taken

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `81d4d21` | **Diatonic keeps the notes as played**: C# in C major plays, records and plays back as C#, and keeps its sharp when the degree moves (+1: D#). The conductor's **SNAP** (Engine knob 4, its `TP_X1`, off by default) puts them in the scale, as `e3a4e30` (taken here 2026-11-30) did always | **taken** (upstream's default, SNAP off) | It reverses a port we carry; the code was ours line for line (`brain_shift`, `brain_note`, `step_note`, `aux_engine_knobs`, `aux_knob`). The conductor's `TP_X1` audited unused here (CC out, Sub page, locks, MOD VIEW, the shared LFO, the store). **Our fix on top** (`e8cdf537`, found in review): `aux_defaults` filled the conductor's spare bytes from `sound_default(EG_HYBRID)`, leaving SNAP's byte at 64 — shown off (`& 1`), but a turn either way clamped to 1, on. `aux_defaults` zeroes it and `aux_knob` steps the bit, so a project saved before (its 64) turns the same; `tests/scenarios/condsnap.xy` failed on both. Upstream's `aux_defaults` takes knit's defaults the same way (not checked whether knit's X1 is non-zero; nothing sent upstream). Saved projects load with SNAP off: a diatonic follower's off-scale notes now sound as written. Tests: `seq_test`'s `t_brain` as upstream's, failing on the old body |
| `59d5eef` (merged by `7a2d168`), `0e7a8c5`, and `4de2234`'s screen string | **Every screen's words, plain and direct**: hints say the control then the action, help cards in whole sentences, pop-ups say what happened, knob, list, trick and shape names spelled out where they fit; the random player's "new note"; REC held while stopped says "KNOBS set up recording" | **taken where the string is ours too** (~210 strings, `a9677029` + `b294c6b9`) | The pages rule ([53](../reson8/53-upstream-capability-programme.md) "Pages and UI"): generic strings follow upstream. **Skipped as not here** (~150): the Slices page and sampler, large type, the MOD track (**taken with landing 6 at `59d5eef`'s wording**, 2026-12-05, "Landing 6" below), USB audio input, engines not here (tartan, acid, rayon), `4de2234`'s "drive off" (our Master out has no such label). **Kept ours** (~15): undo's footer and card, the eight slots' wording ("EIGHT PROJECTS" does not fit the header), the inserts' reason lines, AUDIO TO's rows, the Mix and Effects cards' second lines, the Play page's `TO FX II` knob ("SEND TO FX II" is cut there; the list row has it). Siblings brought in line: "KNOBS reset", "SEQ hold". The reader's table regenerated by `base/tools/gen_words.py` (`aa3113dbc0`; the old files stay for devices in the wild). Image +212 B, layout sweep clean |
| `59d5eef`'s rayon names, on **pm** | rayon's `fall` / `floor` became `fm decay` / `fm hold` | **taken on pm** (`d457e23b`) | PM's names were inherited: LOOM-8's orbit (`52dc960b`), the engine upstream calls rayon, by the same laws ([34](../reson8/34-engine-port-assessment.md)). Ours has them as E4 and X1 (upstream's X1 and X2): E4 `fm decay`, X1 `fm hold`, keyscale unchanged. The presets' tables (`tools/presets`), `lineup_test`, the dump fixtures and the manual's PM screen follow |
| `4de2234` | **The manual in plain language** (364 paragraphs, two passes), its facts put right against the code | **taken as the manual's base** (`2e0f8d5e`, `6cd1b229`) | Our manual was still the imported LOOM-8 text (knit, rayon, cane, slice, samples). It is now upstream's `fa088b9` text with RESON-8's facts on it, so a later manual sync is a diff on shared text. Dropped: knit, rayon, tartan, cane and voile, lace, acid, samples, slice, tulle, export, large type, USB audio input. Deferred to their landings (each brings upstream's paragraph): mod envelopes (6b), the MOD track (6), Master FX, CLIP and the filters (5), landing 7's items. Added: hybrid, pm, pulse, lofi, frames and h1; AUDIO TO, eight slots, undo, tap tempo, the step copy, Debug, our kits, USB MIDI host, our credits. Screenshots are ours (`tools/gen_screens.sh`; `tools/manual_screens.xy` repaired for the current pages, five engine shots added, eight imported engine shots removed), never upstream's |

### Checked, not ported

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `fdb18f4` | A kit's inserts follow its step locks, MOD lanes and the shared LFO (upstream's slots read the project's bytes) | **not here; its test taken** (`24b8370e`) | Our kit slots read the engine's copy every block (`engine.c` `synth_kit_set(SY, t, epar[t])`, landing 8), where locks and `glfo_kits` write. `tests/kitslots.py` (upstream's, MOD's cases dropped: no MOD lanes until landing 6) — 14 checks, 9 fail with the slots fed the project's bytes. Revisit with landing 6: MOD's lanes must reach `epar` for a kit. **Closed with landing 6** (2026-12-05): `kitslots.py`'s MOD cases taken (a lane holds its value over each insert's mix and first knob, a muted MOD track leaves the knob's own sound, a lane on Insert 1's mix with no effect does nothing), and they pass |
| `7feccf0`, `fa088b9` | Export MIDI: the notes as written, on the web export page and in the stems' zip | **n/a** | No `app/render.c` or export page here (the 2026-11-30 and 2026-12-01 rounds' export rows) |

### What the round cost and passed

`make build`: **image 553,016 B** (552,704 at `main` `7d2f9e4e`: **+312 B** — SNAP +72, the words +212, the fix and the
rename +28), free SRAM **42,880 B** (unchanged). `dsp_hash`: **640 cases, 0 differ or gone, 0 new**. `make test` passes
(`t_brain`, `scenario-condsnap`, `kit-slots`, the scenarios with the new words, the layout sweep), `make check` passes.
Review: one finding (SNAP's default byte), fixed above; a sampled check of the strings found no misplaced hunk. No unit
run yet: unit 1's songs with a diatonic follower on off-scale notes will sound as written now.

## Landing 7a: `973c749`, `6dc6ec2`, `befcf7b` (2026-12-03)

Ported on branch `landing-7a-pages` (`33998e1d`..`7bb160af`, off `main` `524d301a`), not yet merged
([65](../reson8/65-ergonomic-band.md) §7a; spec and plan under `docs/superpowers/`). **Ported to** for LOOM does not
move: these are three commits from a range already read, and `fa088b9`'s strings are the ones used.

| Sha | What upstream did | Path mapping and adaptations | Verification |
|---|---|---|---|
| `973c749` | A silent kit's Engine page: the pads faint and bare behind a box (`pic_drumline(..., PIC_VEILED)`, `kit_silent_veil`), the red header line gone | `app/pages.c` `pic_drumline`, `kit_silent_veil`, `draw_engine`'s kit branch, to the same names. `kit_silent_veil` is upstream's, byte for byte; its words are `fa088b9`'s ("SILENT", "only 3 kits play"). This fork's large type is off, so the 64 px box is upstream's geometry and not drawn on the host | `tests/host/kit_silent_pic_test.py` (`kit-silent-pic`), `kits4.xy`'s shot; `dsp_hash` 0 differ |
| `6dc6ec2` | The envelopes' attack, decay and release past 127 to `ENV_HI` 146 (39.7 s) on the same curve; the text capped at the knob's top; a CC and the dice 0..127 | `app/dsp/synth.h` `ENV_HI`, `app/dsp/synth.c` `FIXED`'s six ranges, `app/midicc.c` `cc_par` and `cc_out_param`, `app/ui.c` `act_scramble`, `app/pages.c` `draw_env`. **No text cap needed**: our `PK_MS` text prints 146's time. The Envelope picture's synth widths stop at 127's (`a + d + r` at 146 overran the 208 px). **An LFO on an envelope time keeps 127's depth** where upstream scales by 146, so every value up to 127 means what it did; the LFO's sum clamps at 127 (`pf`, upstream's) | `longenv.xy`; `synth_test`'s LFO-depth case; `dsp_hash` two new cases (`env long amp R146`, `env long filter A146`) |
| `befcf7b` | Play's fourth mode `VM_RETRIG`: mono, every key restarts both envelopes from zero | `app/dsp/synth.h`, `app/dsp/synth.c` (the mode, its range and name, the retrigger branch's test `mode != VM_LEGATO`), `app/pages.c` `draw_play` (`% 4`, upstream's subtitle). **The restart is ours, the owner's (2026-12-02): an overlap**, the old note fading over `RT_FLOOR_S` (4 ms) on the steal fade's ramp (`steal_phase` 3, `fast`) while the new one starts at once on a free voice; upstream's drop to zero in 0.36 ms was not taken. **A tie keeps the filter envelope** (45 §7), upstream restarts both. A full pool restarts the note on its own voice about 4 ms late. No CC reaches `TP_VMODE` here, so upstream's CC note has nothing to port | `synth_test` retrig (a)-(e) (no step above mono's plus the fade's slope: 0.00285 against 0.00549; the onset not delayed), `retrig.xy`; `dsp_hash` two new cases (`retrig felt`, `retrig pm`) |

Cost: image 553,016 → 553,828 B (+812), free SRAM 42,880 B and RAM code 30,112 B unchanged, `dsp_hash` 644 = 640 + 4 new,
0 differ. The unit's `aud all` for retrig against mono is to come with the owner's go.

## Landing 7b: `f7c62c3`, `796d488`, `f823f6c` (2026-12-03)

Ported on branch `landing-7b-mixer` (`54e9e0d8`..`008a63a0`, off `main` `612da0d4`), not yet merged
([65](../reson8/65-ergonomic-band.md) §7b; spec and plan under `docs/superpowers/`). **Ported to** for LOOM does not
move: these are commits from a range already read, and `fa088b9`'s strings and manual paragraphs are the ones used.
`9bf1765` `b59c6ee` `701fd7b` `e30b671` `0c888e3` are specs and notes with no code; they are read for the decisions
the rows cite.

| Sha | What upstream did | Path mapping and adaptations | Verification |
|---|---|---|---|
| `f7c62c3` | The engine's audio mutes: a track on, muted or wet only, a kit's keys one by one, faded, the voices playing on (`engine_amix`; `bus_prepare` and `bus_out`'s dry fade `wetq`; `dvoice_t mq`) | `app/engine.c`, `app/engine.h` (`engine_amix`, `eng_amix`, `eng_akeys`), `app/dsp/synth.c`, `app/dsp/drumline.c`. **Our bus is always on**, so no `bus_prepare`: the wet loop is a second copy in the flash (`bus_out_wet`, `RAM_FAR`), chosen by one test in `synth_bus_out`, so the RAM loop is as before. The mixer state joins `perf_key` (folded into `f`, 8 B); `perf_mute[t]` stays the punch's alone, so a wet kit's sends survive. **A kit muted at the mixer mutes all its keys before its slots**, so its inserts ring out; upstream zeroes the level after them. **A muted kick key mutes the kick-only feed**, upstream's tap ignores it. An idle track's `wetq` snaps to its target in `synth_prepare`. The USB tap of a wet track carries the unfaded pair, taken off `was` | `mixmute_test.c` (ported to our bus and kit paths: under -300 dB muted, sends +0.00 dB wet only, no click by `slew_test`'s measure, the kick's feed 0), `engine_slot_test.c`; `dsp_hash` 644, 0 differ |
| `796d488` | Mix's mutes are the mixer's: the gestures, the drawing, the LEDs, the hints and card, the reader's words, the solo at the mixer, the states saved in `settings_t` (format 34) | `app/ui.c` (`mix_send`, `mix_put`, `mix_sound`, the kit hold), `app/pages.c` (`draw_mix`, hints, card), `app/host.c`, `app/midicc.c`, `app/project.c`. **The states are a section, `MIXR` (24 B)**, not part of `SETG`; no format bump (no old/new conversion). Own-section counts are named (`PROJ_OWN` 4, `PRES_OWN` 2). Our solo lived in `seq.mute`; it is the mixer's now (`solo_mute` gone). `undo_aside` on a mixer change. **The card's line 2 and the hint's tail are ours** ("Kit key held: white mutes sounds. SELECT: FX, master, Setup."; no "\|WHITE play"): SEL on Mix opens the track's list here. The wet "W" in the track's ink | `mixmute.xy` (new), `solo.xy`, `muteout.xy`, `scenes.xy`, `usbtracks.xy`, `store_migrate_test.py` (the `MIXR` round trip and its clamp) |
| `f823f6c` | The arp's 1/4D, before 1/4: `NARPSPD` 12, the default 1/16 index 7; format 33 moves saved speeds one further | `app/dsp/divs.h` (new): the speeds are positions in the delay's division list (landing 2's), 1/32T and 1/64 appended as 11 and 12; `ARP_ORDER` is upstream's order; `ARP_NUM`/`ARP_DEN` gone. **No converter**: an older save's arp reads one step slower; the frozen stores and unit 1's store hold no arp track. "dotted quarter" in `words.tsv` | `seq_test` (indices one further, a note every six sixteenths), `fx_test` (the delay's eleven lengths bit for bit), `synth_test` (the names), `arpfast.xy` and `copylocks.xy` by number |

Cost: image 553,828 → 556,128 B (+2,300; upstream's two commits +1,924, the excess mostly `bus_out_wet`'s 826 B), free SRAM
42,880 → 42,752 B (-128), RAM code 30,112 → 30,176 B (+64, `synth_bus_out`'s branch and far call), `dsp_hash` 644, 0 differ
and 0 new. The unit's `aud all` is to come with the owner's go.

## Landing 7c: `69c6b13` (2026-12-03)

Ported on branch `landing-7c-lowcut` (`a9efc84a`..`f44073f7`, off `main` `5ef45f24`), in `main` (`222b9de9`)
([65](../reson8/65-ergonomic-band.md) §7c). **Ported to** for LOOM does not move: this is a commit from a range already
read, with `fa088b9`'s manual paragraph and strings.

| Sha | What upstream did | Path mapping and adaptations | Verification |
|---|---|---|---|
| `69c6b13` | A per-voice low cut on Play 2's knob 3: a 12 dB high-pass before the voice's filter, off at 0, 20 Hz up | `app/dsp/synth.c` (`low_cut`, `voice_chunk`), `app/dsp/synth.h` (`TP_HPF`), `app/pages.c`, `app/project.c`, `app/container.h`. **Mono**, upstream's formula, as the owner's spec asked. **Its coefficient is made when the knob moves** (`hp_in` against the value; `cq_sig`'s seventh byte), not per sample. **A in the flash**: `low_cut` is out of line and in `RAM_FAR`, called once a sub-block while the knob is up, so the RAM voice loop gains a test and a call (+96 B of RAM code); the spike's A in RAM (+264) and B fused into the loop (+7,896) were measured on the host and not taken (after the unit's figures). **The parameter is appended to `par[]` and packed in `SETG`; a user preset's value is `PRLC`** (a section in the presets object, absent = 0) instead of a preset format bump; a project saved before it is refused with no slot. **No factory preset has a low cut**, and loading one and RANDOMIZE PRESETS set it to 0. **Play 2's page table is `int16_t`**: `TP_HPF` (329) does not fit an `int8_t`; and `-Wconstant-conversion` is an error through a pragma in `app/app.h` and `app/dsp/synth.h`, not a build flag, so `base/` carries no diff. The text reads one constant with the filter (`LOWCUT_OCT` 6.64) | `synth_test` (a reference of upstream's formula; every filter type and the character path; a held voice following the value; the lock), `store_migrate_test.py` (round trip, a pre-7c project refused, `PRLC`), `play2_knob3.xy`; `dsp_hash` 659 = 644 + 15 new, 0 differ |

Cost: image 556,128 → 556,552 B (+424), free SRAM 42,752 → 42,624 B (-128), RAM code 30,176 → 30,272 B (+96), `dsp_hash`
659, 0 differ. Unit 1 (the workspace memo, 2026-12-03): the spike's A, three runs of 60 s, `aud all` on harbor 58.57
(parent), 58.81 off, 60.34 with 60 on every synth track; slot 3 52.30, 52.54, 54.70. **Off costs +0.24** on both: the
spec's "off costs nothing" does not hold on the unit.

## Landing 5a: `0098a06` `fc4a1d5` `2597a49` `b84a4db` `68c8364` `27b9ca0` `c847792` `d16ef2e` `f956e9e`, and `cb4bf4d`'s master half (2026-12-04)

Ported on branch `landing-5a-master-fx` (`e590fb8f`..`3e28da61`, off `main` `1b131b2c`), in `main` (`c14b1864`)
([69](../reson8/69-master-fx.md) §5a; spec and plan under `docs/superpowers/`). **Ported to** for LOOM does not move: these
are commits from a range already read, with `fa088b9`'s strings and manual paragraphs. `0098a06` and `fc4a1d5` are CLIP's
spec and plan, with no code; they are read for the decisions the rows cite.

| Sha | What upstream did | Path mapping and adaptations | Verification |
|---|---|---|---|
| `2597a49` `27b9ca0` `d16ef2e` | CLIP: a drive of 0 to +8 dB into a soft knee after the level, before the limiter, 0 skipping the stage; the drive glides (~10 ms) and a new master takes its first value at once | `app/dsp/fx.c` `master_process` and `master_set`, `app/dsp/fx.h` (`MS_CLIP` in the byte that was `MS_RSV3`, `cg`, `cg_c`, `clip_pk`, `clip_view` in `master_t`). **The knee and the soft ceiling are a cheap rational**, not `tanh` ("cheap on the hot path, accurate where critical"): `x(27+x²)/(27+9x²)` held at 1 from x = 3, the knee `0.5 + 0.3 t`, the ceiling `0.89 + 0.11 t`; the knee's error against `tanh` is at most 0.0071 and the ceiling's 0.0026, and the ceiling is exactly 0.8 and 1.0 where upstream's `tanh` reaches them asymptotically. RAM code 30,008 → 28,060 B with it (the `tanh` inlined once a side had cost +976 B). **No saved byte is new**: byte 3 of `SETG`'s master head | `fx_test` (the knee and ceiling bounds, exact ceilings, the 0.3 sine at 127 peaking at 0.710 against the limiter's 0.75, the glide, 0 equal to never set), `masterdrive.xy`; `dsp_hash` three new cases, `master push 64` / `127` / `stepped` |
| `b84a4db` `68c8364` `c847792` `f956e9e` | CLIP on Master EQ's KNOB 4, CC 19; its name PUSH, the copy review's "drive"; the column beside the curve (the drive up from the bottom, the peaks' depth hanging from the top, `master_clip_depth`) | `app/pages.c` `draw_master`, `app/ui.c`, `app/midicc.c` `CC_MST`, `app/engine.c` (`eng_clip` once a block). Upstream's words ("drive", "drive off"); the 150 px curve and the column as upstream's. HOME + KNOB 4 resets it to 0 | `masterdrive.xy` (KNOB 4 turned on the page, CC 19, the text), `midicc.xy` |
| `cb4bf4d` (the master's half) | The master's colour is a slot of the one effects list: any catalog effect after the EQ, before the compressor, `MS_CTYPE` its id, `MS_CK3` and `MS_CX1..4` more values, on the slot runner from the flash; tape's wow in one pool block; the colour's kernel gone; the page "Master FX"; CC 20 to 23 and 29 | `app/dsp/fx.c` (`master_slot`, the runner called after the EQ; `color_block`, `color_coefs`, `MC_*` deleted), `app/dsp/efx.c` (`wow_run`, `efx_wow_t`), `app/engine.c` (`mst_slot_set`), `app/pages.c` (`slot_offers` for the master, `MS_SLOT`), `app/ui.c`, `app/midicc.c`. **`MS_CTYPE`'s meaning moved with no converter**: a colour's tape opens as the catalog's drive, its sampler as fold. **The five values are a section, `MSTX` (5 B)**, because `SETG`'s head is frozen (54). **A send's tape gets the wow too** (the plan's Q3). The master is not shed. Tape on the master through the runner **skips the dry's copy and the mix loop when fully wet at rest and runs its wow, and its stage when nothing glides, once a block** (ours: the same samples as the pieces, tested against them; the RAM variant of the same loops was built, A/B'd on the unit and dropped) | `efx_test` (the wow bit for bit against the frozen `color_block`; the fast paths against the pieces across changes at all three places), `engine_slot_test`, `fx_test`, `masterfx.xy`, `store_migrate_test.py` (an `MSTX` round trip), `sections_test.py`; `dsp_hash` five new cases, `master fx tape 64`, `master fx tape 64 mix 127`, `master fx sampler 64`, `master fx chorus`, `send tape 64` |
| `fdfddc0` `7c5bb50` (the kit's half) | A kit's sends through its own dynamic filter | **Not taken** (Q8, owner): a sound change to every kit whose dynamic filter is on and whose sends are up, its own decision; it is independent of the master filters. **Taken later**: landing 5 of [90](../reson8/90-loom-v038-programme.md), 2026-12-18 (below) | not applicable |

The master filters' commits (`1642ee5` `b41d5db` `b255529` `fdfddc0` `ae0f33d` `56483de` `64ec2b1`) went with 5b (next section).

Cost, against `main` `1b131b2c`: image 556,552 → 556,064 B (-488), free SRAM 42,624 → 44,800 B (+2,176), RAM code 30,272 →
28,060 B (-2,212), `dsp_hash` 659 → 667, 0 differ and 8 new. Unit 1 (the workspace memo, `../../FM1-HISTORY.md`, the two
2026-12-04 entries): the figures are in [69](../reson8/69-master-fx.md) §5a.7.

## Landing 5b: `1642ee5` `b41d5db` `7c5bb50` `b255529` `fdfddc0` `ae0f33d` `56483de` `64ec2b1` (2026-12-04)

Ported on branch `landing-5b-master-filters` (`8c517db7`..`55f47d5e` off `main` `7e84d646`), in `main` (`ffb9c791`)
([69](../reson8/69-master-fx.md) §5b; spec and plan under `docs/superpowers/`). **Ported to** for LOOM does not move: these
are commits from a range already read, with `fa088b9`'s strings and manual paragraphs. `1642ee5`, `7c5bb50`, `b255529` and
`64ec2b1` are specs and addenda with no code; they are read for the decisions the rows cite. The shape is the one a unit
spike chose (69 §5b.2), not upstream's: upstream's two-pass loop made the filters-off master dearer on the unit.

| Sha | What upstream did | Path mapping and adaptations | Verification |
|---|---|---|---|
| `b41d5db` `fdfddc0` `ae0f33d` (the filters) | Three DJ filters, drums, melodic and mix, with one resonance: a Cytomic 12 dB SVF, a low-pass left of the middle, a high-pass right, 62 to 66 off; the plan a block, the pair loop, the sends skipped when silent (`mf_quiet`), the mix's filter in the master's own loop in RAM | `app/dsp/fx.c`, `app/dsp/fx.h` (`mf_*`, `master_group_filter`, `master_filters_block`, `master_filter_hz`, `master_filter_db`). **The arithmetic is upstream's**, bit for bit against `tests/host/mfilt_ref.c`, a frozen copy of `fa088b9:app/dsp/fx.c:727-913`. **Adapted, on the unit's evidence**: `master_process`'s loop is the parent's, byte-identical (`master_process_core`, 804 instructions, 0 differing; the compressor's step is one macro, `MST_COMP_STEP`), because upstream's wrapper put the filters-off master +0.5 over the parent on the unit (the off cost was `master_process`'s own codegen); the mix's filter runs outside it, in `master_process_mix`, with pass 1 (`master_tail1`, a small RAM function) fired by a hook in `efx_slot_run` after the master's slot, and the filters themselves in the flash. RAM code 28,060 to 28,852 B. **The four values** live in `potx[]` at the end of `master_t` and a busy byte in its head's padding, so the core's offsets are the parent's (upstream grows `pot[]`); per master, no global | `fx_test` (`mfilt_identity` against the reference: both groups, quiet sends, a sweep across the middle, a resonance turn, a stretch past the plan, the mix's two passes; a guard for `master_tail1` with the compressor and a moving level, CLIP off and on; the hook check; upstream's responses), `slew_test`; `dsp_hash` 5 new cases, 667 unchanged, 0 differ. Unit: [69](../reson8/69-master-fx.md) §5b.2, §5b.5 |
| `fdfddc0` (the routing) | The drums' filter on every kit's pair and its two sends, the metronome after it; the melodic filter on the synth tracks' pair and sends before the kits' sends join and before the FX returns; the kits' sends kept apart meanwhile in the stretch's part of the master's output | `app/engine.c` (`render_sub`: `dsn1` / `dsn2`, `gf_d`, `gf_m`, after both cores' sums), read from the master's own state; the shared kit's `drum_post` included, so on the second core too | `engine_slot_test` "the master filters' routing": off pinned to digests taken before the routing, drums LP 0 and melodic HP 127 on one core and with the second core simulated, the returns, the metronome |
| `ae0f33d`'s cost model, ours | (none: upstream priced it by a scene on the FM-1) | `app/host.c` `mfilt_cost`: the unit's figures, per filter and mode, charged while a filter is on or fading | `loadmodel_filters.xy`: the model's +7.3 against the unit's +7.35 |
| `b41d5db` `fdfddc0` `56483de` `64ec2b1` (the page) | GLO's Master filter page between Master FX and Master out: KNOB 1 drums, KNOB 2 melodic, KNOB 3 mix, KNOB 4 the resonance; the knobs' words, three responses drawn, each bar from the centre (`knob_t ctr`, `knob_bar`), the centre catch, HOME resets to off; CC 30, 31, 74, 71 on the master's channel | `app/pages.c` (`P_MFILT`, `mfilt_k`, `mfilt_text`, `mfilt_knob`, `draw_mfilt`; `NPAGES` 32 with a static assert on the cards' masks), `app/ui.c`, `app/midicc.c` (`CC_MST`), `MS_NAME` in upstream's words. **Not ported** then: `draw_mfilt`'s `mod_shown(MODT_MST, ...)` and `mod_tgt_name`, which need MOD's master targets (**in with landing 6**, 2026-12-05: S20); the Mix page's mixer marks in `56483de` came with 7b. **Kept as upstream's own**: `mfilt_text` prints "1000 Hz" for a cutoff of about 999.6 Hz | `masterfilter.xy` (the real knobs, the words, the centre catch, HOME, saved and reloaded, the CCs both ways, the card), `midicc.xy`, `pages.xy`, the scenarios that count GLO's pages, `lint_glo_pages` |
| `b41d5db` `fdfddc0` (the project) | Four master values, a project format step (31, 33) | `MS_DFILT`, `MS_MELF`, `MS_MFILT`, `MS_FRES` (NMS 21 to 25), **`MSTX` 5 to 9 B** and no format step: the element rule loads a 5 B section with the new values at 64, 64, 64, 0 ([54](../reson8/54-store-rules.md)) | `store_migrate_test.py` (a round trip; `mstx_older_case`, a 5 B `MSTX` from a host built at `7e84d646`), `sections_test.py`, the dump fixtures |
| `fdfddc0` `7c5bb50` (the kit's half) | A kit's sends through its own dynamic filter (`dynf_run`, 8 states, `DRUMLINE_BYTES` 2,448 to 2,480) | **Not taken** (Q8, owner; "skipped, its own decision"): a sound change to every kit whose dynamic filter is on and whose sends are up, independent of the master filters. A kit's sends go through the master's drums filter, as upstream's, but not through its own dynamic filter. **Taken later**: landing 5 of [90](../reson8/90-loom-v038-programme.md), 2026-12-18 (below) | not applicable |

A tool added by the port, not upstream's: `tools/lint_master_ranges.py` (an open-ended `>= MS_x` on a master value index
fails `make lint`), after the trap met twice ([69](../reson8/69-master-fx.md) §5b.5).

Cost, against `main` `7e84d646`: image 556,188 to 562,152 B (+5,964), free SRAM 44,800 to 43,936 B (-864), RAM code 28,060 to
28,852 B (+792), `master_t` 852 to 1,136 B of 1,792, `synth_t` 20,736 of 20,864 (unchanged), `dsp_hash` 667 to 672, 0 differ
and 5 new. Unit 1 (the workspace memo, `../../FM1-HISTORY.md`, the two 2026-12-04 entries on 5b): the filters off cost
+0.05 to +0.06 overall and +0.14 to +0.25 in the master's share over the parent (harbor, single runs), on about +8.6; the
figures are in [69](../reson8/69-master-fx.md) §5b.5.

## Round 2026-12-04: LOOM's v0.23 — transitions, any track on any channel

Ranges read: LOOM `fa088b9..0c03d2b` (**7 commits**, tagged `v0.23`), fm1-base `0a31f39f..origin/main` (**none**),
felucca-bsp `14692402..origin/main` (**none**). **Reviewed to** and **Ported to** moved for LOOM in this branch
(`sync-2026-12-04`). The owner asked for all of it (2026-12-04), ahead of the programme's remaining landings; no spec
or plan (a sync round). Each commit was cherry-picked from upstream's history (fetched as `refs/upstream/loom-main`) and
its conflicts resolved by hand, one commit here for each upstream one.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `55147f3` | **Any track on any MIDI channel**: MIDI CHANNEL on a track's SEL list (EDIT), 1-16, for its notes and CCs out and in; tracks can share a channel; FX I, FX II and the master keep 9, 10, 11 while no track is set to them; any channel no track is on plays the track selected; a note still on ends on its old channel (`sent_ch`) | **taken** (quality of life) | `TP_CHAN` keeps MIDI OUT in bit 0, the channel + 1 above it. Our saves held 0 or 1 there, which read the same, so no upgrade step (upstream's pre-format-36 migration is n/a: container format) and `settings_valid` clamps the byte through `tp_info` (`TP_CHAN_MAX`). The port's light is our `eng_midi_hit_ms`; the mute's echo stays keyed by track. The dump shows the byte (`chan (midi out) 1`, fixtures updated). `slicesedge.xy` n/a. `midicc.xy` (T3 on 13 out, in, kept by a save) |
| `b67204b` | **FILL, LAST and NOT FILL** step conditions past the A:B cycles on KNOB 3, at 100/75/50/25 %, a kit sound's own; `to_change` counts the sixteenths to the next scene change (the song's next scene, or a scene cued) | **taken** | `to_change` refreshed in `six_tick` without `mod_tick` (no MOD lanes until landing 6; **`mod_tick` in since landing 6**, after `riser_plan`: S18). The host's `chance` reads `hnumpre`. `seq_test`'s cases, `fillcond.xy` (taps SEQ to reach Steps, as ours start) |
| `b563300` | **Loop a change**: SEQ + PLAY on Song plays the lead-in (LOOP LEAD-IN 2/4/8, not saved) and the slot's first 2 bars, again till PLAY; MIDI clock runs on without a new Start | **taken** | **Against our keys on time** (`e8292bc` as we carry it: `line_plan`, `early_sw`, `mute_ov`, not upstream's): a start keeps our phrase origin (`back` for a loop's bars too), and `line_plan` treats the loop's jump line as an end (`cl_len`), so no step plays early from the song's next slot and no mute is foreseen there. The jump keeps the sixteenth due as due (`do_start` leaves `six_to_next` for a jump) where upstream assigns a bare `carry`, which `lint_seq_clock` refuses: the same timing. The Song page's "looping into slot N" on our `cv_blit`; the Song help card's hint is upstream's. `seq_test`'s four loops, `loopchange.xy` (one HOME to Song: our start page is Arrange) |
| `eedb878` | **A riser into a song slot**: RISER (off, 1, 2, 4 bars) and RISER TAIL (cut, beat, bar, 2 bars) on Song's SEL list; band-passed noise rising -40..0 dB and 250 Hz..12 kHz to the slot, its tail falling; into the melodic bus after its filter and into FX II; the settings in `song_slot_t`'s spare bits | **taken** (capability; cheap by shape, its load not tracked) | Placed after our master group filters and before the sends are gathered (`snd_acc`), so its FX II feed arrives whether the returns run on the first core or the second (`ws_ret`). Our saves hold scene < 32 and bars <= 64, so the new bits read 0: no riser, no format change. `riser_plan` in `six_tick` after `to_change`. Ours on top: the host's `riser` reads `hnum`, `app/dump.c` prints a slot's riser and tail. Nothing runs while no slot has one (one test a sub-block). `seq_test` riser, `riser.xy` |
| `0c03d2b` | A song slot's scene read as it is (5 bits) | **taken, `seq.c` only** | `render.c` n/a (no export here). Ours on top: `_Static_assert(NSCENE == 32)` beside the bitfield |
| `98f1fe3` | Device load tools: GLO's PROJ list, GLO's ten pages; **the FM-1's own projects put back whenever a run stops, a failed step too; no NEW PROJECT at the end** (with autosave it saved over the open slot) | **the safety half taken** | Our `tools/demos/device_load.py` loads from HOME's LOAD PROJECT and `lint_glo_pages` keeps our ten pages; `device_projects.py` (techno_rise) is the retired bank workflow, not in this tree. `new_project()` had no other caller and goes |

### Checked, not ported

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `68bae18` | The transitions handoff (a design brief for the four features) | **n/a** | Upstream's working brief, not a record of this tree; its tape delay (item 2) is not in the range. Revisit when a tape-character delay lands upstream: it would come to the effects catalog by the capability rule |

### What the round cost and passed

`make build`: **image 565,932 B** (562,152 at `main` `a222a41d`: **+3,780 B**; the MIDI channel alone +632), free SRAM
**43,872 B** (43,936: -64), RAM code 28,852 B (unchanged). `dsp_hash`: **672 cases, 0 differ or gone, 0 new** (no case
sets a riser). `make test` passes, `make check` passes. The riser's load is not tracked: nothing runs while no slot has one, and the other three
features add no audio-path work. One reading for the record (unit 1, `../../FM1-HISTORY.md` 2026-12-04): harbor with a
riser into every slot, 60 s, `aud all` 58.23 to 60.33 (+2.10, all in `mix`), guard and drops 0. Its render then moved
into the RAM code (`dsp/fx.c` `fx_riser`, `-O2`, `size_fns.py` `RAM_DSP`): +1.41 on the same run, for 1,308 B of RAM code
(free SRAM 43,872 to 42,560 B), 0.53 points a KB; kept (who called the 1:1 bar arbitrary).

## Landing 6: the MOD track, upstream's at `0c03d2b` (2026-12-05)

Ported on branch `landing-6-mod` (`44a333e8`..`d1b5788b` off `main` `7e540d8b`), merged into `main` with its records
([71](../reson8/71-mod-track.md); spec and plan under `docs/superpowers/`, `2026-12-04-mod-track*`). **Ported to** for LOOM
gains the commits below (the marker above); **Reviewed to** does not move (`0c03d2b`, read 2026-12-04). The rule was the
owner's (2026-12-04): upstream's MOD as close to its code as the tree allows, its names, layouts and boundaries kept,
adapted only at a listed seam.

### Source SHAs

MOD as it stands at `0c03d2b`, not the programme's old citation (`118ed9c..3b6fb68` holds two commits; most of MOD landed
after it). The row at 2026-11-27's "What was skipped" is closed with this.

| Upstream | What it is | Here |
|---|---|---|
| `118ed9c` | the model and playing: `AUX_MOD`, `MOD_BIT`, `LANE_MOD`, `MODT_MST`, `modpat_t`, `patterns_t.mod`/`scene_mod`, `seq.c mod_*`, `s_lock`'s master branch, format 32 | ported (the store our way, S1) |
| `b7681e5` | the page, the controls, the SEL list, Arrange's `MD` row and black key 11, Arrange KNOB 4 "MOD PAT", REC | ported |
| `ce0514d` | a glide sent once a block, letting go, `mod_edit` re-plans, a pattern carried across scenes | ported (its master-filter half was 5b's) |
| `63da01e` | `settings_valid` accepts `trk_sel == AUX_MOD` | ported (S2) |
| `2a7a649`, `5a5942c`, `867b8aa` | MOD VIEW for lanes, the takeover from the value playing, KNOB 4 sets the lane only | ported |
| `cb24f02` | "this lane": GLIDE/STEP, TARGET TRACK/PAGE/KNOB, LEARN TARGET, `mod_lane_retarget` | ported |
| `50fa4c3` | the five shapes, PRESETS cycling them | ported |
| `8e49f3f` | `modsave.xy`, `seq_test`'s "mod leave" | ported |
| `4498eb1`, `82a0fb4`, `bc9b433`, `4de2234` | the manual's MOD paragraphs | ported with our facts (S25, S38) |
| `fdfddc0` | `mod_tgt_name` names the master filters | ported |
| `3574aca` | `PAGE_BTN`'s `{B_SEQ, P_MOD, 1}` | ported |
| `30032b4`, `59d5eef` | MOD's strings | ported at `59d5eef`'s wording (three refusals shortened, S38) |
| `e8292bc` | `P_MOD` in the keys-on-time exclusion | ported into our form (S17) |
| `fdb18f4` | `tests/kitslots.py`'s MOD cases | ported |
| `072cca2` | its `RT_MOD` and `mod_update` lines | ported (landing 3 had left them out) |
| `b67204b`, `eedb878`, `b563300` | `to_change`, `riser_plan`, loop a change, around `mod_tick` | already here; `mod_tick` placed after them (S18, S19) |
| `3b6fb68`, `22b7acd`'s MOD half, `fcff2b9`, `6c794da`…, `796d488`'s MOD bit, `a1f509a`/`26f4fbd`, `7501901` | the techno demo, the delay converter, slices, the solo's MOD bit, the live mirror, knit | n/a |
| `4c43de6`, `c45306c`, `e50c0d0` | the mod envelopes | **ported 2026-12-05 (landing 6b)**, section "Landing 6b" below; `e50c0d0` n/a (our generator writes no envelopes) |
| `2b007ca` `fd86d23` `c40d4d2` `d967346` `1278e06` `801995f` `3a0c7ac` `e85cc0d` | upstream's spec and handoff notes, stack profiling | none |

### Path mappings

Every file keeps its path. Upstream's lines are at `0c03d2b`; ours at `d1b5788b`.

| Upstream | Ours |
|---|---|
| `app/seq/pattern.h:228-266` (the MOD block; `patterns_t.mod`, `scene_mod` last) | `app/seq/pattern.h:212-270`: the block's comment, `AUX_MOD`..`lane_mod_tgt` (`:219-232`), `mod`/`scene_mod` at `patterns_t`'s end (`:255-256`), the prototypes; `lane_alloc_at` (ours, S35, `:274`) |
| `app/seq/pattern.c:51-100` | `app/seq/pattern.c`: `modpats_init` `:51`, `mod_lanes` `:59`, `mod_lane_find` `:67`, `mod_lane_add` `:75`, `mod_lane_retarget` `:86`; `lane_alloc` `:115` calls `lane_alloc_at` `:122` |
| `app/seq/seq.h:331-341`, `:406-410` | `app/seq/seq.h:365-374` (`seq_t`'s MOD fields), `:389-400` (the semantics comment, `seq_mod_hand`, `seq_mod_value`, `seq_mod_resend` (ours, S29), `mod_scale_six`) |
| `app/seq/seq.c:1251-1653` | `app/seq/seq.c`: `mod_owner` `:1355`, `lane_rt_trk`/`lane_gone` `:1390-1397` (S5, S30), `adv_k` `:1506`, `mod_active` through `mod_hands` `:1509-1750`, `seq_mod_resend` `:1751` (ours), `seq_mod_hand` `:1762`; `lock_put`, `lane_forget`, `locks_tick`'s curve branch, `locks_release` in place; the hooks in `six_tick` (`mod_tick` `:4520`, after `riser_plan`), `bar_end`, `seq_advance` (`adv_k`, `mod_hands`, `mod_update` before `locks_tick`), `do_start`, `stop_now`, `seq_init` |
| `app/engine.c:481`, `:547-548`, `:646-660`, `:1043-1045`, `:1560-1561`, `:2137` | `app/engine.c`: `apply_param`'s hand `:733`; `host_mst_live` `:798`, `mst_modm`/`mst_modv` `:802`; `s_lock`'s master branch `:897`; `C_MASTER`'s hand `:1356` and its all-again (`b`, S29); `C_ALL`'s and `C_FX`'s resend `:1342`, `:1374` (S29); `mst_finish`'s drain `:2022` (S8); `mst_slot_par` `:205` and `engine_master_all` `:549` (ours) |
| `app/pages.c:1555-1760` (targets), `:3582-3637` (SEL list), `:4312-4327` (`MD` row), `:7765-7990` (`draw_mod`), `:296-303` (`ui.mod_*`) | `app/pages.c`: MOD VIEW's `mv_take`/`mv_value` and our `mod_drawn` `:1460-1530`; `mod_val` `:1709`, `mod_lo`/`mod_hi` `:1713-1728`, `mod_slot_pg` (ours, S28), `mod_target_ok` `:1759`, `mod_knob_v`, `mod_tgt_name` `:1836`, `mod_page_param`, `mod_pages`, `knob_target` `:1862`, `kmod` `:1878`, `mod_shown` `:1896`, the pickers to `mod_pick_param` `:1968`; `mod_knobs` `:2481`; `list_mod_target`, `list_mod` `:3749-3800`; the `MD` row in `draw_arrange` `:4414`; `slot_seen` `:6234` (ours, S28); `draw_mod` `:7455` |
| `app/ui.c:2921-3175` (the editors), `:193-194` (LEARN in `set_tp`), `master_to`, `track_select`, `key_plays`, `presets`' `case P_MOD` | `app/ui.c`: `mod_edited` `:3956`, `mod_set_shape`, `mod_knob` `:3975`, `mod_step_tap` `:4097`, `mod_clear_held`, `mod_row_lane` `:4139`, `mod_retarget`, `mod_free_knob`, `mod_retarget_step`, `mod_select_lane` `:4208`, `mod_add` `:4217`, `mod_learned` `:4243`; `mod_preset` `:4318` and `PAGES[P_MOD]` (S32); LEARN in `set_tp` and `master_to`; ours: `take_stage` `:377`, `mod_lanes_get`/`set` `:817-850`, `xl_room`/`xl_mod_in` `:858-870`, `U_MOD` in `undo_regs` and its apply, `undo_mod` `:1047` |
| `app/project.c:39-40`, `:57-59`, `:552-553`, `:635-645`, `:682-689`, `:913`, `:921-922` | `app/project.c`: `RAW_LEN31` `:46` and `mod_last` `:51`; `settings_valid` `:455`; `lock_range`/`aux_top` `:500-532` (`main`'s); `patterns_clamp` `:536`; `load_stream`'s length `:824`; the unknown length refused `:1237` |
| `app/host.c:533-583`, `:990-1036`, `:1889-1990` | `app/host.c`: the same words, plus ours (S39); `app/dump.c:470` the MOD lines (S24) |
| `tests/host/seq_test.c:3786-4293`, `tests/scenarios/modtrack.xy`, `modknobs.xy`, `modsave.xy`, `tests/kitslots.py` | the same paths (our sink; `preset 2 bass` for `acid_line acid`) |

### Adaptations

The seams are the spec's §3 table, each with its reason; [71](../reson8/71-mod-track.md) §2 says where each sits:

- **S1-S27**, as designed: the store's lengths (S1); `settings_valid` (S2); `patterns_clamp` (S3); no slices (S4, S5);
  `udiv100` (S6); Master FX's values through `mst_slot_set` and the drain after our tails, one `mst_slot_par` helper
  (S7, S8); our choice ids and "a target nothing reads is excluded" (S9, S10); our master slot map (S11); Q8 (S12);
  `ui.in` (S13); 64-bit page masks, `P_MOD` after `P_STATUS` (S14, S15); our Arrange inks (S16); our keys on time (S17);
  `mod_tick`'s and `mod_new`'s places (S18, S19); `draw_master`/`draw_mfilt` through `mod_shown` (S20); `scenemute`
  (S21); `U_MOD` (S22); the lane drop (S23); the dump (S24); the manual (S25); no `migrated` (S26); `mod_drawn` and the
  band lint (S27).
- **Found while building**, now rows of the same table: **S10b** (a kit key's knobs on a non-kit, a kit's porta,
  volume, filter envelope and low cut: the walk found no reader); **S28** (a slot's knobs judged and named by our slot
  page's words, an FX track's page 2 a list, `kmod` through `mod_knob_v`, `slot_seen`); **S29** (`seq_mod_resend` after
  `C_ALL`, `C_FX` and the master's all-again; `engine_master_all`); **S30** (`lane_gone` matches the record's target and
  parameter as well as the generation: **a deliberate departure from upstream's generation-only check; a sync must
  not revert it**, and `loadlanes.xy` fails if it does); **S31** (the kind's slice in `track_select`); **S32**
  (`PAGES[P_MOD]`, `mod_preset`, `page_knobs`' fall-through); **S33** (refusals before the undo stage, `mod_learned`
  returning int, the scene edits' undo order); **S34** (the REC take's staging, REC's step read once under `plat_lock`,
  `take_stage`); **S35** (`lane_alloc_at`, `gen` as pool index in undo images, `U_XL`'s image locks first and MOD lanes
  in the room left); **S36** (`mod_lo`/`mod_hi` and S3's clamp through `lock_range` and `aux_top`, refused targets
  dropped at load); **S37** (`cv_blit(0, MAIN_Y)` for `main_blit()`, `noinline` for the stack check, `mod_drawn_take`
  under `plat_lock`, the `NPAGES` and `NLANE` asserts); **S38** (three refusal texts shortened; the manual's CC
  sentence, upstream's own stale since `55147f3`); **S39** (our host words).
- Two of `main`'s fixes, picked into the branch, meet MOD: `33aa3ec6` (`lock_range`, picked as `17ad4874`; MOD's clamp
  through it, `12a1dcb0`) and `ac7a318e` (`aux_top`, picked as `d56dcde3`).

### Verification

- **Ported tests**: `seq_test`'s `t_mod_*` (glide, step, before the first value, hand, over a lock, scene, mute, edit,
  leave, master, `mod_lane_add`), `modtrack.xy`, `modknobs.xy`, `modsave.xy`, `kitslots.py`'s MOD cases.
- **Ours**: `seq_test`'s loop-a-change restart, `mod_tick` after `riser_plan`, a lock waiting under a lane, a shorten,
  the hands' cap; `engine_slot_test` (a lane on Master FX's amount with and without `mst_pend`, `mlive.NAME` for every
  master target); `store_migrate_test.py` (the round trip, `RAW_LEN31`, an unknown length refused with the slot's objects
  unchanged after a save attempt, a torn save, the clamp); the target walk (`mod_targets_test.py`: 11 kinds, 454 targets,
  0 failed, `WAIVED` empty); `lane_loops_test.py`; `modsel.xy`, `modtake.xy`, `modundo.xy` (every MOD edit undone and
  redone byte for byte), `modxl.xy`, `modresend.xy`, `modview.xy`'s lane lines, `loadlanes.xy`, `keys_tick.xy`,
  `pages.xy`; `lint_band_reads_test.py`; `songkit_test.py`'s MOD cases. 172 scenarios under the undo guard, which fails
  the run since `44a333e8`. `dsp_hash` 672 cases, 0 differ, 0 new.
- **Cost**, against `main` `7e540d8b`: image 565,912 → 587,160 B (+21,248; MOD alone +21,116, over the spec's +13 to
  +19 KB, accepted), free SRAM 42,560 → 42,280 B (-280, 20 B under the spec's floor, accepted), RAM code 30,160 B and
  `UH_BYTES` 5,076 B unchanged.
- **Unit 1** (the workspace memo, `../../FM1-HISTORY.md`, 2026-12-05; figures in [71](../reson8/71-mod-track.md) §7):
  with the stress pattern harbor, whale and slot 3's song played with no under-runs, guard 0, drops 0 (72.04-72.07,
  70.42-70.44, 66.84-66.85 against the parent's 58.00, 57.74, 52.53); MOD idle 58.29 on harbor. The bar is met.

## Landing 6b: the mod envelopes, upstream's at `c45306c` (2026-12-05)

Ported on branch `landing-6b-menv` (off `main` `c6e9d6d0`, with `main`'s low cut `c38225b9` and sliced erase `9d179cf0`
merged in), with its records (spec the design, plan beside it;
[54](../reson8/54-store-rules.md) has the store's line). **Ported to** for LOOM gains the commits below (the marker
above); **Reviewed to** does not move. The rule was landing 6's, the owner's (2026-12-04): control-rate code, pages and
the store plumbing as close to upstream's as the tree allows, adapted only at a listed seam; the audio path rebuilt in our
shape (SYNC's "How a taken capability is ported depends on where it runs"). The owner's two rulings of 2026-12-05: upstream's
shape, two envelopes stepped and written every chunk, with only bit-identical optimisations; and a project saved before
6b loads with the envelopes off, which reverses the design's first reading ("refused").

### Source SHAs

| Upstream | What it is | Here |
|---|---|---|
| `4c43de6` | two per-voice mod envelopes: `TP_ME*`, the target table, `me_prepare`/`me_chunk`, ENV's two pages, the SEL rows, MOD VIEW's ticks, dots and pictures, the lock overlay, the host words, format 36, presets 20, the manual | ported (the store our way, S11; presets as `PRME`, S11) |
| `6a2dd6f` | upstream's spec on its storage | none |
| `c45306c` | RELEASE on the knobs, SUSTAIN on SEL, release default 64 (the row of the 2026-11-30 round) | ported with `4c43de6`; `ACTION_NAME` says "SUSTAIN" where upstream's still says "RELEASE" (its slip) |
| `e50c0d0` | `tools/presets/lib.py`'s `NOMENV` release 64 | n/a: our generator writes no envelopes (a factory preset turns them off) |
| `50a0f3a` | `me_chunk`'s loop pragma for clang only | taken with `me_chunk` |
| `4c43de6`'s MOD contact | `mv.mp = {-1, -1}`, `mod_target_ok` taking `TP_ME*` | ported (S10) |
| `4c43de6`'s sophie, 909 tanh, packed masks, seven presets, `projects.xy`/`copypaste.xy` picks | | n/a (non-goals) |

### Path mappings

| Upstream | Ours |
|---|---|
| `app/synth.c`, `app/synth.h` (the data, tables, `menv_*`, `me_prepare`, `me_chunk`, `voice_chunk`'s `lk`, the starts and releases, `mod_publish`) | `app/dsp/synth.c`, `app/dsp/synth.h`: `TP_ME0` after `TP_HPF` (S1); `ME_P`, `ME_TARGET` (15 entries, S2), `menv_targets`, `menv_target_ok(par, i)` (S3), `menv_target_par`, `menv_defaults`, `menv_def`; `me_coef`, `me_prepare` (once a block a track), `me_chunk`, `voice_chunk`'s `P`/`pf` macros on `lk`/`lk2` (S4), the quick path's part bits (S5), `pulse_cost_of` (S17) |
| `app/pages.c` (`P_MENV1`/`P_MENV2`, `tp_page_param`, `list_menv`, `draw_env(which)`, `mv_menv`, `ktp`, `par_now`) | `app/pages.c`, the same names, at `c45306c`'s knob order; the cutoff's tick (S9) |
| `app/ui.c` (`A_ME_*`, the card, `set_tp`) | `app/ui.c`; undo through `set_tp` and `U_SOUND` (S13); `xl_dead` and `par_sound`/PASTE SOUND for the ids (S14, S16) |
| `app/project.c` (format 36, `menv_defaults` for older), presets format 20 (`user_preset_t.me[14]`) | `app/project.c`: the fourteen ids in `par[]` and `SETG` (three strides read, S11); the presets object's `PRME` section, 224 B (S11); `app/container.h` |
| `app/host.c` (`param_of`'s `m1tgt` … `m2loop`) | `app/host.c` through `tp_appended_name` (S12); `app/dump.c` |
| `tests/host/synth_test.c`'s envelope cases, `tests/scenarios/menv.xy` | the same paths, on our engines; ours: `menv_walk.c`, `menvmod.xy`, `menvpreset.xy`, `modview.xy`'s envelope lines, `dsp_hash`'s 30 new cases, `store_migrate_test.py`'s older-stride cases, `mod_targets_test.py` (526 targets) |
| `docs/MANUAL.md` "Mod envelopes", the ENV sentence, the page table's row (`0c03d2b`) | `docs/MANUAL.md`, with our engines' targets in words; `docs/img/screen-menv.png` from `tools/gen_screens.sh` |

### Adaptations

The seams are the spec's §3 table, each with its reason:

- **S1** the ids: `TP_ME0` after `TP_HPF`, in `lock2[]` past `TP_I2EF`. **S2** the table: 15 entries, upstream's order less
  its knit, rayon, tulle and tartan rows. **S3** `menv_target_ok(par, i)` through `tp_info_par`, and a target read only at a
  note's start is excluded. **S4** the overlay's copy: our `lock[]` then `lock2[]`, `P` and `pf` macros on `lk`/`lk2`.
  **S5** the quick path takes the long way for the part a moved target sits in (`dsp-quick` checks it). **S6** the rate:
  every chunk, upstream's. **S7** the count: two, upstream's. **S8** the note events on our paths (a steal's new note and
  retrig's second voice from 0, `me_release` in `voice_take` and `retrig_key` as ours: upstream releases only in `voice_release`, the mono restart from where they are, legato carries on). **S9** no fold of the offset into
  the cutoff (our `m->cut` is the voice's own); `mp` set for the cutoff. **S10** MOD refuses TARGET, and every `TP_ME*` on a
  kit or MIDI track. **S11** the store: `par[]`/`SETG`, user presets in `PRME`. **S12** the host words through
  `tp_appended_name`. **S13** undo through `U_SOUND`. **S14** a sound taking a track: `menv_defaults`, `xl_dead` keeps a lane
  or lock between synth engines; a factory preset and RANDOMIZE PRESETS set both off. **S15** the CPU1 stack (margin kept).
  **S16** the ids past `NTP_SOUND` travel with a sound by hand (PASTE SOUND, `par_sound`, a user preset, the dump). **S17**
  `pulse_cost_of` prices X3/X4 at the envelopes' reach.
- **Not S1-S17** (each with its reason; a sync must not revert them):
  - `tracks_v1` calls `menv_defaults`: a v1 store converted gets the envelopes' defaults, not zeros (zeros would read as
    amount -100 %).
  - `me_prepare`'s cache key adds `TP_E1`, `TP_E2` and `TP_X1`: `tp_info_par`'s ranges for a target (h1's instrument, a
    hybrid set, lofi's mode) change with them, and so does the range an envelope scales over.
  - `me_prepare` bumps `cq_gen` when a target, amount or range changes (not for attack, decay, sustain, release or loop):
    the corollary of the spike's S0 level key, so a held voice's cached chunk is remade.
  - `own == 0` (a voice's tail after an engine change) skips `me_chunk`: the envelopes freeze and an active pitch
    envelope's cents drop at the change (a step on a tail a few chunks long); no overlay is fed to the old engine
    (Review Focus 1).
  - The `ENV_*` enum lives in `synth.h`, with host accessors for the tests.
  - The walk refuses three targets upstream reads at the note's start or not at all: hybrid X4 everywhere, hybrid X2 on a
    keyed set, lofi X1 on the step chip (S3's own rule; spec §7 amended). The Setup page still names them.
  - Host-only hooks (`PLAT_HOST`, no firmware code): `modcutdiff`, `drawnT.P`, `envcap` (pages.c's `env_cap`), `setglen`,
    `presetsnoprme`, and the `synth_host_*` accessors the tests read.
  - `tp_text_par` shows "-" for a target `menv_target_ok(par, ..)` refuses; `INS_P`'s table is resized
    (`TP_HPF + 1 - TP_FXMODE`); `par_now` clamps to the range.
  - The spike's scores are `tools/demos/menv_spike.py`.
  - FX I and FX II refuse `TP_ME*` explicitly (redundant with the `AUX_FX` branch; no voice reads them).
  - The pages: `A_ME_*` after `A_TEMPO`, with `pick_sets` explicit; `ACTION_NAME` "SUSTAIN" (upstream's "RELEASE" is stale
    since `c45306c`); `list_slot_row` added; no acid, Osc 2 or Mod pages (no such engines); the dot waits for MOD VIEW;
    the Envelope card's second line is ours; the scenarios walk to the pages with SELECT (neither tree's ENV cycles).
  - A project saved before 6b loads with the envelopes off: `settings_unpack` reads three strides (6b's,
    `main`'s before 6b, the one before the low cut) and `menv_defaults` fills the rest; any other length is refused.
    Upstream's format 36 refused nothing (it read its older as off).
  - Spike (spec §8): three optimisations, bit-identical, chosen on the unit: **O1** the quick path keyed on the written
    byte, **O2** no overlay copy on a chunk where each envelope's byte equals the track's own, **O3** `me_chunk` skips an
    envelope in `ENV_OFF` at level 0; plus an early-out in `me_prepare` for an envelope off and off before (idle cost). O4,
    a kept overlay (+1,344 B), bought 0.33 points a KB, under the 0.5 bar ([70](../reson8/70-ram-for-cpu.md)): not taken. The
    flags are gone, the landing is the one set. The unit's figures are the workspace memo's (`../../FM1-HISTORY.md`,
    2026-12-05).

### Verification

- **Ported tests**: `synth_test`'s envelope cases on our engines, `menv.xy`.
- **Ours**: `menv_walk` (every engine and target `menv_target_ok` takes must move the voice against the same note with the
  envelope off, every exclusion checked refused: 19 rows), `mod_targets_test.py` (526 targets, 0 failed), `dsp-quick`,
  `dsp_hash` 702 cases (672 + 30), 0 differ, `store_migrate_test.py` (three strides, a torn save), `menvmod.xy`,
  `menvpreset.xy` (the `PRME` section), `modview.xy`'s envelope lines and the dot, `menv.xy`'s undo by dump equality and the
  caption read.
- **Cost** (the build's own figures at the branch head, `main`'s sliced erase merged in): free SRAM 42,248 → 38,648 B,
  `synth_t` 20,736 → 21,696 of `SYNTH_BYTES` 21,824, RAM code 30,160 → 31,776 B (all of it the merged sliced erase),
  presets object 3,692 of 3,840 B.
- **Unit 1**: the spike's runs and the settled choice are in the workspace memo (`../../FM1-HISTORY.md`, 2026-12-05).

## Round 2026-12-05: LOOM's v0.24 — a tester's sessions, REC's auto and extend, variable patterns

Ranges read: LOOM `0c03d2b..83245cf` (**32 commits**, tagged `v0.24`/`v0.24.1`), fm1-base `0a31f39f..origin/main`
(**none**), felucca-bsp `14692402..origin/main` (**none**). **Reviewed to** and **Ported to** moved for LOOM in this
branch (`sync-2026-12-05`). The owner's decisions (2026-12-05): the variable patterns and a track's group are **landings
of their own**, not this round; the linker's folding is **taken with a `dsp_hash` check**. Each taken commit was applied
by hand onto our pages (`ui.in`, the kinds' slices, our page set) and recorded as one commit here, naming its shas.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `84658b0` | A kit's step locks on Sub, Play 2 and Sends name the drum they reach; REC held while playing says PLAY keep recording; Steps' hint says OCT bars past 16 steps | **taken (pages)** | Our melodic Steps hint keeps "hold to copy" at 16 steps. The slice loop presets' mono and the samples page's line are n/a |
| `7575d0a`, `55332d1` | A track picked opens on a bar its pattern has (a 16-step track showed steps 17-32 and a tap made it 32); the bar chosen is kept for the tracks that have it | **taken (fix)** | The bar is the content kind's here (`kinds[]`, since `e5cca570`), so `bar_want` / `bar_cut` sit in `in_kind_t` and the chosen bar crosses one kind's tracks; MOD's own bar handling stays. `barclamp.xy` runs on T2..T4 (T1 is a kit); `modsel.xy` and `inslice.xy` give their note track 32 steps so bar 2 is inside it |
| `786346d`, `1ba1b0a`, `295b973` | **REC's MODE auto, overdub, replace, extend**: extend grows the pattern a bar at its end while a take records (to 64 steps) and trims it to its last bar with notes when the take ends; auto, the default, extends an empty pattern and overdubs one with notes; growth starts with the take's first note | **taken (quality of life)** | Upstream's bits: rsv[3] `REC_EXTEND` 32, `REC_OVERDUB` 64 beside rsv[2]'s `REC_REPLACE`; neither in `DEV_BITS3`. A project saved before opens in **auto** (its overdub was the zero bit), as upstream's. `rec_mode` in `app.h` so the dump reads it ("setting rec auto": fixtures). The host's `recmode` takes the four words and `expect recmode` is the index (`setup_cmds.xy`, songkit's `RECMODE`, `take_replace.xy` and `tempo.xy` turn twice for replace). `recextend.xy` upstream's plus an undo and redo of a grown take (ours) |
| `2b77f68` | While recording, Steps shows the bar the playhead is in, unless a step is held | **taken** | On `ui.in`. `recfollow.xy` |
| `d9e0675` | A track left with ALGORITHM lets its keys go as if lifted: a held arp plays on (it stopped every arp) | **taken (fix)** | `seq_keys_let_go` behind `engine_keys_off`, whose callers are upstream's two. The host's `heldT`, `arpT` upstream's; `keysheld` without the panel keys' count (this host keeps no record of them). `arpswitch.xy` fails on the old `keys_all_off` |
| `fec6ab7` | A mono track's note arriving while its voice still fades out a steal is the note that voice starts, never a second voice (a held note stuck for good under the load guard) | **taken (fix)** | Ours did it for retrig's fall only; the check now covers mono and legato after retrig's. `monosteal.xy` reaches `held5` 2 without it. `dsp_hash` 672/0 |
| `fb9fe75`, `1120f21`, `83245cf` | A kit's black key picks **and plays** its sound while the pattern plays, on Steps and the sound pages; SEQ held picks it silently | **taken (quality of life)** | Through our `dsound_show`. `kitpick.xy`, `kitpages.xy` upstream's |
| `9a172aa` | TEMPO on GLO's Setup list, ALGORITHM in whole BPM | **taken** | The list's first row (ours has no VERSION row); refused with MIDI CLOCK IN as KNOB 1 is. `setuptempo.xy`; `bluetooth.xy` goes to AUDIO TO by name |
| `6fa858c`, `3c38fcb`, `6d8728d` + `fe4d4c8` + `ffa84e0`, `74aac00` | Hints where a tester got lost: EDIT held says ALGO change engine and KEYS play; Sends says the effects are on GLO; Arrange's footer says ALGO track and which scenes OCT shows, the mute centred, the lanes 84 px; after an undoable edit the footer says how to undo for 3.5 s | **taken (pages)** | Arrange is the net of three commits (a chip drawn and taken back); its enc line is empty as upstream's. The undo tip says **HOME+OCT- undo**, our keys. `6d8728d`'s PATTERN knob label is n/a. `undotip.xy` with our undo keys |
| `b3b8c7c` | ld.lld's `-O2` (string tails shared) and `--icf=safe` with `-faddrsig`: 3.7 KB upstream | **taken (optimisation; owner: with a `dsp_hash` check)** | Our native arm of `tc()` now reads `FM1B_OPEN_CFLAGS` / `FM1B_OPEN_LDFLAGS` (the carry list above); `tools/build.sh` sets the defaults. **−4,472 B of image.** RAM code the same instructions (two address words into `.text` differ). `dsp_hash` runs on the host build and does not see the link; the firmware's stack, multiply and register checks and the base suite (121) pass. The flash code's layout moves |
| `aa5a44c` | The manual's Questions | **taken where the answer is ours** | Without tartan's chords, the samples page and the Loom FM-1 name question; the pump answers as ours (everything but the drums ducks) |

### Its own landings

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `d016a97`, `0273206`, `2df5732`, `eb608ea`, `30c83c6`, `a064603`, `5188493`, `b37fede` | **Variable patterns**: steps on a pool of 64-step pages (format 37, a migration), patterns and MOD patterns up to 256 steps, LENGTH by bars past 64, jumps to 253, the Bar page's view removed (Steps 2 is QUANT, GATE, GROOVE, SHAPE), DELETE BAR, `pat_st`/`pat_stw` | **done 2026-12-06** (branch `landing-varpat`; section "Landing: variable patterns" below) | It changes PATT's layout in our store (a migration and a recovery review: [54](../reson8/54-store-rules.md)), the steps' RAM, the sequencer's and MOD lanes' step access, and runs beside 6b. Control-rate: ported close to upstream's code when it lands. REC's extend then grows to 256 as upstream's |
| `33901c5` | **A track's group**, drums or melodic (Play 2's GROUP): its throws, fills, octave and master filter; a drums-group synth renders on the first core into the drums' sum | **done 2026-12-06** (landing "a track's group", section below) | Audio-path routing and the core split: rebuilt in our shape (the porting rule above); not on a unit yet |

### Checked, not ported

| Sha | What upstream did | Decision | Why |
|---|---|---|---|
| `e14ce75` | The samples page makes kits (Make a kit), `kitdata` | **n/a** | No samples page or user samples here |
| `1259313` | The Firmware Hub's card (`fmhub.json`), firmware.json's engine count | **n/a** | Upstream's identity, not ours |
| `a26de7a` | `mod_plan`'s `MV` both `int` | **n/a** | The macro is `2df5732`'s (lanes on pages): comes with that landing |

### What the round cost and passed

`make build`: **image 584,768 B** (587,304 at `main` `88232cb7`: **−2,536 B**; the features +1,936, the linker −4,472),
free SRAM **42,248 B** (42,280: −32), RAM code 30,160 B (unchanged). `dsp_hash`: **672 cases, 0 differ or gone, 0
new**. `make test` passes, `make check` passes, `make test-base` passes (121). Behaviour a user meets: REC's MODE now
opens on auto, so recording into an empty pattern grows it; a kit's black keys sound while it plays. No unit run yet.

## Round 2026-12-06: LOOM's v0.25 — the arp's gate and chords, the LFO past four knobs, a pump on kicks

Ranges read: LOOM `83245cf..3329564` (**6 commits**, tagged `v0.25`), fm1-base `0a31f39f..4860f8c` (**1 commit**),
felucca-bsp `14692402..origin/main` (**none**). **Reviewed to** moved for all three and **Ported to** for LOOM and fm1-base
in this branch (`sync-2026-12-05b`). The owner asked for all six LOOM commits (2026-12-06), as a sync round, no spec or
plan. One commit here for each upstream change (two pairs taken together), applied by hand onto our tree.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `2bae88e`, `4792ae3` | A track's pump LFO on source 11, **kicks** (`DUCK_KICK`): every kit track's kicks (black key 1, or a key on the kick model), a muted one too | **taken** (owner) | `pump_drum` triggers it where the master's `PB_KICK` is keyed. No store change (a value past the old range). `synth_test`'s `pump_run` with the kick cases (another track's hit leaves it; a kick ducks) |
| `4d3c702`, `3329564` | **The arp's gate** a knob: `TP_AP1` `ARP_GATE_LO` 1..127, ~1..100 % of the period (was short / medium / long), lockable; another player chosen starts a knob that means another thing from its default | **taken** (owner) | `set_tp`'s player change, upstream's. **Ours:** the gate is `Pq * len / 127` without overflow (`Pq / 127 * len + Pq % 127 * len / 127`), so 127 ends on the next note exactly (upstream's falls up to 126 Q8 short). **No converter** ([54](../reson8/54-store-rules.md)): upstream's format 38 is n/a here; an arp track saved before reads its 0..2 as a gate (0 the default 64; **1 and 2, medium and long, about 1 %**). `pop.xy` takes the default; `hyperpop.xy`'s `ap1 short` is `ap1 32` now (25 %, the old short; the review's find: the word is refused by a percentage knob), though that score stops earlier here anyway (`samples`, LOOM's sample page, not in this tree); unit 1's eight slots hold no arp track (its backup, 2026-12-06, read with `main`'s simulator: every player off but one random). A converter keyed on a marker section (`ARPG`, as 54's rule asks) measured +264 B of flash; **not taken** (no converter for now). `seq_test`'s arp cases upstream's; the arp-off order case on gate 127 (64/127 is no half; the step two steps long); `offs-full` at 114/127; `arpfast.xy` turns to 114; the dump fixture (every track's `ap1` default 64); `sections_test`'s `BIG` 2,784 → 2,775 (the project object 998 → 1,007 B packed) |
| `140b9ab` | **The arp's KEYS**, notes or chords (the Hold page's KNOB 2): each held key gives the arp the strum's chord on it, in the conductor's key and scale; a step's one note its chord | **taken** (owner) | The bit is `trk_t.wv_plays` bit 3: **the same byte** as upstream's `rsv[3]` (our weave's names for upstream's `rsv[0..3]`), so no store change; PLAYS' write keeps the other bits. **Ours:** `undo_sound` before the toggle (the undo guard refused it), KEYS in `draw_players`' hash (our page redraws on change: the subtitle stayed stale without it), the dump's `T arp keys`, the host's `arpkeysT` and `weaveT.plays` masked to bit 0. `seq_test`'s KEYS case, `arpchords.xy` upstream's plus its undo |
| `78bd10d` | **The LFO's control past a module's four knobs**: the synth module goes on to the engine's other knobs a mod envelope moves, the filter's fifth is the low cut; each voice's value through its copy of the locks | **taken; the audio path in our shape** (SYNC's porting rule) | `lfo_ext` over `ME_TARGET`'s X1..X4 (upstream's X1..`TP_RFB`, less the engines not here) through **`menv_target_ok(par, ..)`**, so S3's exclusions hold for the LFO too (hybrid's X4, a keyed set's X2, STEP's crush); ours offers hybrid stretch/width, pm fm hold/keyscale, pulse ring/saw, lofi crush, frames' scan envelope, h1's by instrument. `lparam_of` builds the control's names for the sound asked last (one table, not one per engine: +56 B free SRAM); `set_tp` resets a control past a new module's last. **Ours:** the range in `trk_t`'s padding after `me_ps` (`lx_on`, `lx_lo`, `lx_hi`; capped at 127 as `lscale`), not upstream's `lfo_x`; `lfo_lock` writes our `lock`/`lock2` overlay after `me_chunk` (an envelope's value is the base); a voice of another engine takes none; the quick path's part the target sits in takes the long way (low cut 2, hybrid's width 4, as `me_part`); `cq_gen` moves when the route starts, stops or moves (**defensive**: the quick check passed without it on these cases). The recursion `tp_info_par` → `lparam_of` → `lfo_ext` → `menv_target_ok` → `tp_info_par` is bounded in `app/fm1.toml`'s `stack_bounds` (the firmware's `stack_check` refused it). `dsp_hash` **702 → 715** (13 new: each engine's control, the low cut, under an envelope, let go mid-note at two phases), **0 differ**; `dsp-quick` passes and **fails with the part marks removed**. `synth_test`: the controls per engine, six controls moving the voice against the same note at amount 0 %; `lfoctl.xy` on the hybrid. **On unit 1** (the workspace memo, 2026-12-06): against the same LFO inside the four, +0.39 to +1.84 of `aud all` (eight scores, `tools/demos/lfo_ext_spike.py`), guard 0, drops 0; the voices' overlay copy and `prep`'s per-block `lfo_ext` (a cache would take the latter: the to-do's row). Nothing runs while no track routes past four (one test a chunk) |
| fm1-base `4860f8c` | The SD card put in SPI mode (CMD0, selected) before the panel's first command: a card in SD mode reads the panel's data line and some then refuse ACMD41 until power is lost | **vendored, inert** | RESON-8 builds no `FM1B_SD`. Called in our `lcd_start` (the split boot's first half) after the power-on wait, before SWRESET; clock back to 4. Compiled and linked with `sd = true` for the check (then reverted) |

### What the round cost and passed

`make build` against `main` `5a3c33e2`: **image 594,036 → 595,576 B (+1,540)**, free SRAM **38,480 → 38,536 B (+56)**, RAM code
31,776 B (unchanged); every firmware check passes (stacks: main 7,296 of 12,288 B, interrupt 3,852 of 5,120 B).
`dsp_hash`: **715 cases, 0 differ or gone, 13 new**. `make test` passes, `make check` passes. `make test-base`: 117 pass,
four failed on `main` already (`mirror`, `font-cache`, `font-pack`, `font-trim`: `device/gfx.c`'s `lcd_blit_clear` was
undeclared in the base's own test builds since `13383089`, the Steps playhead's scan gate); **fixed after the merge**:
`tests/mirror_test.c` and `tests/font_trim_test.c` stub it as `plat_host.c` does (sent at once), 121 pass (owner,
2026-12-06: a sync round leaves no such row behind). Behaviour a
user meets: the arp's gate is a knob and an old arp's length reads as a near-silent gate; a pump can follow every kick; the
arp can play chords; the LFO reaches the second page and the low cut. Unit 1: see the workspace memo (2026-12-06).

## Landing: a track's group, upstream's `33901c5` with `66a56eb`'s synth half (2026-12-06)

Ported on branch `landing-group` (off `main` `45473f67`; spec the design,
plan beside it), with its records. **Ported to** for LOOM gains `33901c5` and `66a56eb`'s synth half (the marker above);
**Reviewed to** does not move. `66a56eb` came first because the group's knob is on its Play 2.

### Source SHAs and commits

| Upstream | What it is | Here |
|---|---|---|
| `66a56eb`, synth half | Play {mode, glide, bend, octave}, Play 2 {-, -, low cut, volume} | `447aa6c0`. MIDI keeps its old Play and Play 2 (upstream's MP override too). Play's only MOD lane target is now glide (bend and octave are not targets); volume is a target on Play 2 |
| `33901c5`, sequencer half | `perc` per track, `seq_is_perc`, `punch_group_of`, the octave's group, no -12 on a drums-group note, the drum-rhythm fills | `912ef435` |
| `33901c5`, pages | GROUP on Play 2's KNOB 1, in `wv_plays` bits 1-2 (no format change), the manual | `7d62bb2f` |
| `33901c5`, audio | a drums-group synth track's voices into the drums' sum on the first core, the drums' punch mask, the octave's +1200 cents | `72682614`, then the fix round `bd1383ca` (the group's vibrato depth as upstream's) |
| (ours) | the unit round's two scores of harbor | `8d2a6460`, `tools/demos/group_spike.py` |

### Adaptations

- **No slice terms:** `33901c5`'s slice track has no counterpart here.
- **A MIDI track is never in the drums group:** `ui_frame` copies 0 to its `perc` and `trk_drums` is false for it (ours).
- **The fill's three parts** of a drums-group synth track are its lowest, middle (`fill_notes[nfill/2]`) and highest notes
  (ours); upstream's fills are a kit's.
- **The render on the first core** runs after `synth_split_ready`: the track's bus leads (`synth_voice_trk`) are taken out
  of `ws_ord` into `dg_ord` before the shared kit's voices go in and the queue turns, rendered into `perc_l`/`perc_r` and
  the drums' sends, with `c2_late` between. Our shape, not upstream's; `groupfilter.xy` covers the master filter taking or
  leaving each by group, a held note keeping its voice.
- **`synth_drum_tracks`: n/a.** A track's voices are already on one core here (`synth_render_on` renders its group with the
  lead voice). **`LIST_ROWS` 42: n/a.**
- **The warble's vibrato depth follows the group** as upstream's (`perc ? PUNCH_VIB_DRUM : PUNCH_VIB_MEL`); the high-pass stays
  a kit's.
- **`perc` sits in `seq_trk_t`'s padding** of `loop_span`: `seq_t` unchanged, 8,688 B.
- **Spec 7's two test lines are covered by argument, not scripted:** the pump (`MST_RUN` reads the same perc/mel sums
  the `groupfilter.xy` filter cases prove), and "an old project loads melodic" (bits 1-2 are 0 in every project saved
  before, and `projnew` gives 0).
- **Undo:** a GROUP turn is `undo_sound` (ours, as the arp's KEYS). **A copied track does not take the group** (as the
  arp's KEYS).
- **Host:** `group T drums|melodic|0`, `expect groupT`, the dump's `Tn group` line.

### What it cost and passed

`make build`: image 595,592 B at `61777ed7` -> 595,832 (Play / Play 2) -> 596,700 (sequencer and pages) -> **597,268 B**
with the audio half and its fix round; free SRAM **38,504 B** (8,192 kept spare), RAM code **31,776 B** (`61777ed7`'s
not recorded), CPU1 stack 2,072 of 2,560 B (margin 256 kept). `dsp_hash`: **0 differ**. Scenarios `group.xy`,
`groupfilter.xy`; `seq_test` groups and group-fills. `make test` and `make check` pass. **On unit 1 since 2026-12-06** (passed; the workspace memo). The unit
round (`tools/demos/group_spike.py`'s two scores of harbor, T3 "turbo keys" melodic and in the drums group) is deferred
by the owner (2026-12-06) to the next landing's install: merged without it.

## Cold DSP helpers, shared math and bus gains (2026-12-06)

LOOM's `tools/size_fns.py` maps to RESON-8's `tools/size_fns.py`. The port takes
`4cb74bd9a16d177ffba9eb4508b6b8af7cc8f0fb` (`cold_helpers`) and
`3a9b88c3bd6ecd259a6c87808d815c1183e13573` (`share_math`) against this tree's existing
COLD lists and RAM call rewriting. The first marks internal helpers referenced exclusively from size-optimized
functions, including their own helpers. Keeping `step_arp_end` out of line exposes its existing stack frame in
the note-off cycle, so `app/fm1.toml` records its one-frame bound. The second lets the linker share out-of-line
fastmath definitions within each optimization tier after the RAM inlining pass.

The local placement extracts the level, send and pan gain calculations from `synth_prepare` into
`prepare_bus_gains` in `app/dsp/synth.c`. Its caller still sets `bus_on` afterwards, so the gain initialization
uses the previous stretch's state. The IR pass places this helper in RAM and rewrites the crossing call.

Native LLVM against `9fb5c031` produced a 596,016 B app. The two passes reduced it to 587,776 B with
38,504 B free SRAM. Adding bus gain preparation produced 587,976 B with 37,832 B free SRAM, including the
8,192 B reserve. RAM code grew by 660 B and total SRAM use by 672 B. The static stack maxima matched
the build with both size passes.

On unit 1, the bus gain trial ran the first 20 seconds of each saved song with both passes as its control.

| Saved song | Mean load, control → RAM | Slowest block, control → RAM |
|---|---:|---:|
| Slot 3 | 56.25% → 54.66% | 96.9% → 95.2% |
| Slot 4 | 59.13% → 58.68% | 95.2% → 93.0% |

Both completed with zero guard trips or dropouts. The owner chose the bus gain placement after comparing
it with the full `synth_prepare` placement (9,920 B extra SRAM) and the independently tested parameter signature
loop (224 B extra SRAM). The device returned to its recorded pre-test firmware.

### Follow-up size trials (2026-12-07)

| LOOM source | RESON-8 paths and adaptation |
|---|---|
| `07b07c13479febdb9b2bcbb44e072ffbee230459` | `tools/size_fns.py` marks the six sequencer event handlers cold. The existing `step_arp_end` stack bound covers the resulting out-of-line call. |
| `c0dcf3e77c6b02791c5484a37d4303da6729f6c7` | `tools/size_fns.py` marks the seven sequencer bookkeeping functions cold. The local lock-ramp and key paths are used as they stand. |
| `bd660292f789043df72736107d3a348e6f7ca3f9` | `app/dsp/drumline.c` keeps four kit render functions out of line with their local signatures and optimized loops. `tools/size_fns.py` adds their chunk-rate gain setup, `control`, to the cold list. |

Combined native build `4928B6F7` against `a2d8388e`: 595,856 → 583,064 B of linked flash, leaving
14,884 B in the app slot. Free SRAM is 33,624 B and RAM code is 32,436 B on both builds. Main, interrupt and CPU1
stack checks passed. `make check` and `make test` passed, including `dsp-hash`, `dsp-quick`, sequencer,
drumline and slew. The emulator test was skipped because its toolchain was unavailable. The combined build is a
trial. Individual size deltas and device timing await measurement.

## Landing: variable patterns, upstream's `d016a97` to `b37fede` (2026-12-06)

Ported on branch `landing-varpat` (rebased onto `main` `c6d86eff`, its old-reader leg still against `d6d69775`; spec the design,
plan beside it), with its records. **Ported to** for LOOM gains the
eight shas (the marker above; `4cb74bd` came with main's own port, "Cold DSP helpers, shared math and bus gains" above, and the landing's own commit of it was dropped at the rebase); **Reviewed to** does not move. The owner answered the design's four questions as
recommended (2026-12-06): the undo's +4,600 B, `cold_helpers` first, a saved loop cleared at load with songkit's loop retired,
80 pages. On unit 1 (2026-12-06, the workspace memo): harbor and harbor with its busiest patterns at 256 steps play alike, guard 0, drops 0 (`tools/demos/longpat_spike.py`).

### Source SHAs and commits

| Upstream | What it is | Here |
|---|---|---|
| `d016a97` | steps only through `pat_st` / `pat_stw` | `fc7d4920` |
| `0273206` | the pool of 80 pages of 64, `pat_copy`, PATT's three lengths, `pages_from_old` | `50c45fe9` (the fixture), `f5c80d2f`, `b906bf86` (the fix round) |
| `2df5732` | locks on pages (`lane_page`, `LV(step)`, the handover and `lane_sib`) | `12cf76c1` |
| `eb608ea` (the behaviour of `30c83c6`) | patterns and MOD patterns to 256 steps, LENGTH by bars past 64, jumps to 253, notes in beats | `a7314591` |
| `a064603` | the Bar page's view gone, Steps 2 (QUANT, GATE, GROOVE, SHAPE), a saved loop cleared at load | `35155d7c` |
| `5188493`, `b37fede` | DELETE BAR (a one-bar pattern is cleared) | `5f7f6846` |
| `30c83c6`, `a064603`, `5188493`, `b37fede` | the manual | `5f7f6846` (DELETE BAR), `35155d7c` (Steps 2) and `bc69ae42` |

### Adaptations

The spec's section 8 table, S1 to S11: **S1** the undo images a pattern (`UNDO_PAT` 3,080 B, `UH_BYTES` 5,076 -> 9,676;
an undo or redo that needs a page the pool has not is refused whole, NO ROOM; DELETE BAR counts its pages and lanes first);
**S2** `pat_free` zeroes the pages it lets go, and `patterns_clamp` clears every page no pattern names; **S3** three PATT
lengths by 54's length rule, `PROJ_FORMAT` unchanged; **S4** the bar is the content kind's; **S5** Steps 2 on our page table;
**S6** `jump_to`, `start_at`, `skip_pos` in `seq_trk_t`'s padding (`sizeof` 372 before and after, `seq_t` 8,688 B);
**S7** songkit's `Clip.loop` and the host's `loop` and `expect patloop` retired; **S8** songkit to 16 bars, 256 MOD steps,
jumps to 70; **S9** the undo's lane images keyed by parameter and page; **S10** `tools/lint_pattern_copy.py` and
`tests/host/lane_steps_test.py`, both in `make lint`; **S11** store tests on our fixtures (`store_p64.bin`, saved by
`d6d69775`, frozen; `old_reader_test.sh`'s second leg) for upstream's `migrate36.xy` and `store_v36.bin`. Also ours: KEEP AS
PATTERN never writes into the B it weaves (a track weaving with its own track takes the next empty pattern, or NO EMPTY
PATTERN), `act_rotate`, `act_double` and `paste_steps` across pages with their room counted first (LOCKS FULL / NO ROOM).

### Not ported

`pat_held` / `pat_hold` and upstream's undo struct (section 5 of the design); the slice lanes' clauses and `cuts_stress.c`;
`fm1.toml`'s `pool_spare` 1,984 -> 1,664 (ours is the 8 KB kept spare); `export_midi.xy`'s and `loop.xy`'s edits;
`migrate36.xy` and `store_v36.bin` (S11).

### Left as upstream has it

Arrange's pattern bar is scaled by `NSTEP`, so a 16-step pattern draws at 1/16 of the width (was 1/4); REC's extend is not
stopped by an empty pool (NO ROOM is said, the notes past it are not stored) and `rec_written` shares bits by step mod 64.
Each is a row in [the to-do](../reson8/TODO.md).

### Diverged after the landing

**The bar queue retired** (`24f1f8c0`, the final review's cleanups, 2026-12-06): upstream keeps `seq_bar_go` and `seq_trk_t`'s
`bq_go`/`bq_f`/`bq_e` with `next_pos`'s bar-line branch, and `crop_dirty`; here they are gone, since Steps 2 dropped the
keys that queued a bar and the host's `loop` went with S7, so only `seq_test` reached them. `seq_test`'s two queued-jump
cases and the host's `expect loop` went with them; a saved loop (`lstart`/`lend`, saved bytes) still plays, as `t_loop`
pins. `seq_trk_t` 372 -> 368 B; image 594,632 -> 594,432 B (-200), free SRAM 33,592 -> 33,624 B; one test fewer per step in
`next_pos` (the sequencer's per-step code, flash, run from the audio interrupt; nothing per sample). A later port that
touches `next_pos` or `seq_bar_go` takes upstream's lines without the queue.

**DUPLICATE BAR counts its page first** (`e53db2f7`, the same cleanups): upstream's `act_dup_bar` copies the bar and lengthens the
pattern whatever the pool holds, so a full pool kept the new length and the undo stage with the copy's steps nowhere.
Here it counts the page the copy needs before anything moves, as `act_rotate`, `act_double` and `act_del_bar` do: NO ROOM,
nothing changed, not even the undo stage (`barroom.xy`). Image 594,432 -> 594,500 B.

**An edit's room counts the pages the pool takes back** (the same cleanups, after the review's note): upstream's room
checks count only free pages, while `pat_page_new` also takes back a page wholly past another pattern's length when none
is free, so a pool holding such pages refused an edit its writes would have fitted. Here `pat_pages_room(P, tp)` counts
both, never `tp`'s own, and is what `act_rotate`, `act_double`, `act_del_bar`, `act_dup_bar` and the undo's image check
use; and `pat_page_new` never takes back a page of the pattern it writes (upstream's can: DOUBLE writes the copy before
the new length is set). `pat_pages_free` and `expect pagesfree` keep meaning the free pages. Image 594,500 -> 594,628 B.

### What it cost and passed

Image 597,204 B at the parent -> 589,440 (`cold_helpers`) -> 589,460 -> 591,664 -> 593,012 -> 595,488 (256 steps) -> 593,140
(Steps 2) -> **594,048 B** (DELETE BAR) of the slot's 597,948; free SRAM 38,504 -> **34,368 B** (the undo's +4,600 B and the
pool's -456, the 8 KB kept spare untouched), RAM code 31,776 B, stacks main 7,296 / interrupt 3,852 / CPU1 2,072 B.
`dsp_hash`: 0 differ (no file under `app/dsp/` changes). New: `store_p64.bin` and its dump, `seq_test`'s pages, lock-pages,
long pages and mod pages, `longpat.xy`, `undopages.xy`, `weaveown.xy`, `delbar.xy`, `barsteps.xy`, the store's p64 and clamp
cases. `make test`, `make test-base` and `make check` passed at each task. A build before this landing refuses a project
saved now (OLD FORMAT, no slot, nothing written over). On unit 1: the unit round passed (the workspace memo,
2026-12-06, has the figures).

## Round 2026-12-07: LOOM's preset slots and the MOD track's page, fm1-base's backlight and the SD write's end

Ranges read: LOOM `3329564..e1dcb02` (**3 commits**, after the `v0.25` tag, so in no release yet), fm1-base
`4860f8c..94bfb85` (**3 commits**), felucca-bsp `14692402..origin/main` (**none**: its head is the marker). **Reviewed
to** and **Ported to** moved for LOOM and fm1-base in this branch (`sync-2026-12-07`). Applied by hand onto this tree;
the base's three are near-diffs, its files differing only where the replay list above says.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `e6d6a8a` | **SAVE AS PRESET says what a slot holds** ("U3 BASS 2", "U4 (empty)"), as the kit slots do; the user preset names a boot loads end in a 0; a **Rename** beside each slot on the presets web page | **taken, the firmware half** | The tree's own numbers and buffers: `NUSER_PRESETS` 16 (not 64), so `list_sound` builds "U3 BASS 2" or "U3 (empty)" from `user_presets[u].name` (12 B) through `s_cat`/`num_s`, where `kit_label` builds "K3 (empty)". The load's terminator is **already here another way**: `presets_load` zeroes `name[NAME_LEN - 1]` (`app/project.c`, upstream's `user_name` is our `user_presets[].name`), so its `project.c` line is n/a. The manual's SAVE AS PRESET bullet says the row does this. **The web half is not taken**: this tree has no presets page (`app/web/` is `emu` and `words`) and no `tests/host/presets_web.mjs` |
| `49c377b` | **ALGORITHM past the MOD track** comes back to the page it was reached from (`ui.mod_from`; SEQ or EDIT *on* the MOD track: Steps or Engine), not always Steps; **HOME + PRESETS cues a scene by SWITCH SCENES AT**, as the white keys do (was always the next bar) | **taken** | `ui.mod_from` in our pages.c struct (beside `mod_pat`/`mod_lane`); the MOD branches of `track_select` and `page_button`, inside our own (the kind swap, the bar rules): upstream's guard (`> P_SONG`, not `P_MOD`) with our page numbers, so a MOD track reached from Steps 2 (`P_BAR`) comes back there. Upstream's shape is kept in `page_button`, which arms Steps or Engine on SEQ or EDIT *pressed* on the MOD track, even on its own page (a press is the user naming where the way back goes); `track_select` does not re-arm. **And LEARN** (ours, S22): `mod_learned` jumps to the Lanes page from wherever the knob was turned, which `track_select` cannot record when that page is a GLO one, so it records it before the jump; without that the way back was whatever page the MOD track was first entered from (found by the review, 2026-12-07; `modpast.xy` and `modtrack.xy`'s ALGORITHM section have the cases). The repeated expression became `scene_when()` in `app/ui.c`, used by `scene_key`, our Arrange page's `arrange_preset` and HOME + PRESETS; `midicc.c`'s `cc_scene` already read the flag and is left as it is. **Tests**: `tests/scenarios/modpast.xy` (upstream's, our page names) and `tests/scenarios/scenepresets.xy` (upstream's, our `sceneat end` in place of its SEL navigation). Both **fail on the pre-round tree**: modpast on six page checks (everything came out on Steps), scenepresets on `expect scene 1` (2, after 2.2 s) |
| `e1dcb02` | SWITCH SCENES AT's "pattern end" is **"T1 end"**: the words only, since the cue waits for T1's pattern and not the longest track's (the key's spoken line, the footer's hint, the SEL row, the cue on Arrange) | **taken, the words** | Ours was already T1's pattern (`seq.c` `bar_len_update` reads `tpat(s, 0)`), so nothing behavioural came with it. `app/ui.c` (the spoken cue), `app/pages.c` (the footer's hint, the SEL row, `draw_arrange`'s cue), `app/dump.c` (the dump's own name for the setting, so `loom_dump` and the screen agree; nothing pins the old word), and the manual's three places. The scenario's first line moved with it |
| fm1-base `6716f33`, `12f0a0d` | **`plat_backlight`**: the screen's brightness 4..16, PWM on PA2 from the 10 kHz tick with the lit ticks in bit-reversed order (no colour shift); PA2 lit wherever the tick stops — every flash window, the radio's start, a crash — because the FM-1's driver latches off after ~0.5 ms dark; a host stand-in (`expect backlight`), the browser emulator dimmed, a test app (`tests/bl_app`) | **vendored** (nothing here sets a level yet) | Near-diff into `base/` (`plat.h`, `plat_fm1.c`, `bl_tick` in `main_fm1.c`'s tick, the crash screen full, `radio.c`, `unity.c`, `plat_host.c`, `web/emu`, `tests/bl_app`), then adapted where this tree parts from upstream's (below, "Fixed here"): the level's floor comes from TIMER5's rate (`device/bl_pwm.h`), the state machine itself moved into `device/bl_pwm.h` (so `bl-floor` drives the firmware's own code with PA2 stubbed), the flash window and the radio's start relight PA2 while the app has dimmed it **or the tick last left it dark** (a level asked for a moment ago has not reached the pin), a crash takes the level to full, and the host's boot resets it. `FM1_FLASH_ENTER()` is defined in our `unity.c` in the same block as `FL_ERASE_JOB`. Its cost at full: about a dozen instructions a tick and no PA2 write (dimmed: a write a tick); three bytes of state (`bl_level`, `bl_lit`, `bl_ph`), which the aggregate free SRAM does not move. **Verified**: `make test-base`'s `bl-app` and the new `bl-floor` (123 targets), the pi32v2 build and its checks. **Not verified here**: the emulator's half (no emcc on this Mac, as before). The app's half is a Setup row: [the to-do](../reson8/TODO.md) |
| fm1-base `94bfb85` | **SD**: an app's write ends when the LCD borrows the bus, as a read does (CS let go with CMD25 open made an m-card refuse the next block and every open after it); `FM1B_SD_PARK 1` parks, for a card known to take it | **vendored, inert** | RESON-8 builds no `FM1B_SD`. `tests/sd_stream_test.c`'s two cases are upstream's and pass (`make test-base`'s `sd-stream`) |

### Fixed here, found by this round's own runs

- **`base/device/main_fm1.c` — `log_dec` was behind `FM1B_BLE`**, while the audio profiler's readout (rated-320,
  `aprof.h`) calls it in every app: a device build of any app without Bluetooth failed at `call to undeclared function
  'log_dec'`. The backlight's test app, built for the device to check it links, was the first one. The helper is now
  unconditional, as its caller is; one place, so no lint.
- **The backlight's level follows TIMER5's rate** (`base/device/bl_pwm.h`, `plat_fm1.c`): upstream's floor of 4 assumed
  the 10 kHz tick, while this base also runs TIMER5 at 5 and 2 kHz — a level 4's three dark ticks are 600 us at 5 kHz
  and 1,500 us at 2 kHz, past the ~0.5 ms after which the FM-1's driver latches off (the review measured exactly those,
  with PA2 stubbed). `bl_floor` takes the lowest level whose longest dark spell is within 300 us: 4 at 10 kHz, 8 at
  5 kHz, full at 2 kHz; `plat_backlight` clamps to it, so a level outside is the nearest safe one. `tests/
  backlight_floor_test.c` (`make test-base`'s `bl-floor`) pins the runs and the floors at each rate.
- **A requested level reaches PA2 before a flash window can trap it dark** (`base/device/bl_pwm.h` `bl_relight`):
  `plat_backlight` set the level at once and left the pin to the next tick, so asking for full while the tick had left
  PA2 dark and then entering an erase left it dark for the whole window — past the latch. The relight now also writes
  when the tick last left it dark (`|| !bl_lit`); at full and lit it still writes nothing, which is the boot's hold. The
  test drives the same code through a stubbed PA2: its resume case (the window lights a dimmed backlight, the tick
  comes back at phase 2 lit and takes phase 3 dark) fails without that tick, the transition case without the guard, and
  every clamp case is seeded away from its answer - a setter that does nothing, ignores a zero or clamps nothing fails;
  so does a tick that returns early at full instead of advancing the phase.
- **The boot's backlight hold stands over a store check's flash window** (`base/device/unity.c` `FM1_FLASH_ENTER`,
  `radio.c`, `plat_fm1.c` `plat_backlight_relight`): upstream lit PA2 in every flash window, and `ota_boot_cleanup`
  runs its erase between `lcd_start` (which holds the backlight off) and `lcd_finish`, so a dirty staging area lit the
  panel early. The hook now relights only while the app has dimmed the backlight; at full level, which is what the boot
  holds it at, nothing is written.
- **A crash screen is full whatever the level was** (`base/device/main_fm1.c` `fm1_fault`): `plat.h` promises it, and the
  tick still running would have dimmed it back to the app's level.
- **The host's boot resets the level** (`base/host/plat_host.c`): every start is full (`plat.h`), and a simulated `power`
  kept the app's old level; `tests/bl_app/tests/bl.txt` has the case.
- **The SD test's own words, and its read case** (`base/tests/run_tests.sh`, `sd_stream_test.c`): the default run
  ends a write and opens another, and the test said "a write is parked" and the suite's comment said "kept open"; the
  mode is named now. Its "a plain read" case lent the bus first, which in the default mode had already ended the write,
  so it proved nothing there: the lend is park mode's now, and the read ends an open write in both modes.
- **`base/tests/tests.mk` — five ordering prerequisites** for the tests that share a directory: `mirror-viewer` and
  `mirror-png` after `mirror`, `flash-image` after `host-flash-dump` and `host-flash-load` after `flash-image`, and the
  font tests chained (`font-pack` after `font-trim`, `font-cache` after `font-pack`). Under `-j` the base run met the
  race (a viewer reading a stream not yet written; `cmp: EOF on full.bin`; `no 1 MiB image there`), on the parent as on
  this branch; the suite's `make test-base` now passes at `JOBS=8` and at its default `JOBS=4` (123 targets each).

### Not taken, with the reason

- `e6d6a8a`'s web half (above): there is no presets page in this tree. Revisit when one comes here.

### What the round cost and passed

`make build` against `main` `3263d88f`: **image 595,472 → 595,856 B (+384)**, free SRAM **33,624 B** on both, RAM code
32,436 B on both, and every firmware check passes (main stack 7,288 of 12,288 B, as before; the interrupt's 3,852 → 3,848 of
5,120 B, the relight helper's path). `dsp_hash`: **716 cases, 0 differ or gone, 0 new** (no file under `app/dsp/` changes). `make test` passes;
`make test-base` **123 of 123** at `JOBS=8` and at its default `JOBS=4` (two more than before the round: `bl-app` and `bl-floor`), once
the five ordering prerequisites above were added — without them, and on the parent too, `-j` failed on the tests that
share a directory (a different set each run); `make check` passes. The device build of the backlight's test app, which
found `log_dec`, is part of the check here rather than of the suite: the base suite builds its test apps for the host
only. Nothing here changes what a project holds,
so no store migration and no unit round: a firmware from this branch plays and saves as `3263d88f` does, with the new
words, the slot row and the MOD track's page memory. The backlight stays inert until a page sets a level.

## Round 2026-12-09: upstream's card build skipped; the sustain pedal, the panic, USB audio over flash writes

Ranges read: LOOM `e1dcb02..9190d7a` (**112 commits**, after `v0.25`), fm1-base `94bfb85..c191340` (**38**), felucca-bsp
`14692402..34a15b9` (**2**). Upstream spent the range on **its card build**: samples streamed from the SD card (`./build.sh
--card`, `FM1B_SD`, fm1-base's `lib/cards`, `card_samples`, `card_files`, DD4 packed copies, tulle's streamed grains, the
card samples page). **The card build is skipped whole** ("they currently focus on external SD card
stuff, we could skip those"): RESON-8 builds no `FM1B_SD`, and nothing of it is vendored, not even inert, so the base
diverges from upstream's in `lib/cards/`, the SD driver, the card hooks named below and their tests. Revisit when the
owner wants card samples. What the range has beside it was read commit by commit; **Reviewed to** moved for all three,
and **Ported to** for the commits below.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `3c06ce4` | **The MIDI sustain pedal (CC 64)** on the tracks of its channel: a key let go keeps its note, and a recorded note lasts, till the pedal comes up; with no player, RAND and the arp (kits as before) | **taken**, close to upstream (control rate) | Our `key_in`, `players_follow_par`, `keys_all_off`, `keys_let_go` and the key queue are upstream's shape, so it is upstream's code: `player_t.pedal`, `pedal_set`, `KQ_PEDAL`, `seq_pedal`, `engine.c`'s CC 64 arm through `engine_ch_tracks` (any track on any channel, `55147f3`, is here). CC 64 was not mapped to anything here, so nothing loses it. `seq_test.c`'s three cases are upstream's and pass; `tests/scenarios/panic.xy`'s last part drives it as MIDI in (`held1` 1 under the pedal, 0 when it comes up) and fails on `main`. The manual's MIDI section says it |
| `f5dd18c` | **Hold SEL and press PLAY: every sound stops at once** (~8 ms, whatever its release; a stolen voice's waiting note dropped; kits choked and MIDI's notes off as before; the song plays on), and ALL NOTES OFF does the same | **taken; the synth half rebuilt** | Our voices have no `CHOKE` note: `synth_choke_all` releases every sounding voice and sends it down retrig's own fade to silence (`steal_phase` 3, `fast`: `RT_RATE`, 4 ms), which drops a stolen voice's pending note (`pend_held` 0) and turns a voice fading in back down. Called from `C_PANIC`, so Setup's ALL NOTES OFF gets it too. The press is caught before HOME + PLAY in `ui.c`'s input, and SEL marked used so its release opens nothing. The card build's half (`cardplaying`, the card streams) is n/a. `dsp_hash` does not move (717 cases; the panic is no case). `tests/scenarios/panic.xy`: a release of 127 ringing, then SEL + PLAY: voices 0 within 40 ms, still playing, still on Arrange, "ALL NOTES OFF" said; on `main` all four fail. The manual's how-to table has upstream's row |
| fm1-base `203198e` | **`backlight = true`**: the brightness only when a firmware asks; without it no tick work, no relight in a flash window, `plat_backlight` does nothing (~120 B) | **taken; RESON-8 leaves it off** | By hand over our adaptation of the backlight (round 2026-12-07: `bl_pwm.h`, `plat_backlight_relight`): `FM1B_BACKLIGHT` (default 0, `unity.c`) wraps `bl_s` and its three functions (`plat_fm1.c`, with upstream's two stubs), `bl_tick` in TIMER5, the relight in `radio.c`'s start and `FM1_FLASH_ENTER`; the host's `plat_backlight` returns early; `build.py`'s key and help; `tests/bl_app` turns it on. No page here sets a level, so `app/fm1.toml` has no `backlight` line: the Setup row that sets one turns it on ([the to-do](../reson8/TODO.md)). `bl-app` and `bl-floor` pass |
| fm1-base `20c0a45` | The resource region **written through `st_buf`** 256 bytes at a time: an app's `APP_BACKUP_BUF` in cache RAM failed every write | **taken** (a defect not yet ours) | Our lender, `proj_stage`, is ordinary SRAM, so no write failed here; taken because cache RAM is still on the table here ([59](../reson8/59-sram-corners.md) §4), and then it would be. `st_buf` is `plat_store_buf` here: the resource push runs as its own backup command, with no store operation holding it. `tests/host/res_test.c` (ours) gets a 256-byte `st_buf` stub beside `bu_buf`, or it does not compile |
| fm1-base `c191340` (device), felucca-bsp `5c56fb5`, `34a15b9` | **USB audio kept up while the flash is written**: it drops a packet past ~0.3 ms with the interrupts off, so sliced erase windows of 200 us (`FLS_SLICE_US`, `FLS_SLICES_MAX` 1000), **page programs in suspended windows too** (`fl_write_sliced`, 128 B a window) for the store's and the data area's writes (an update's stay one window a page), USB due every 0.5 ms by the clock as well, the log's longest tick gap with where it ended (`pc`); `FLS_GAP_HOOK`, `fm1_reti`, `FL_PROG_CHUNK` | **taken** (the defect is ours) | RESON-8 builds `FM1B_ERASE_SLICED` at the BSP's default 1,000 us windows, with `usb_audio_in`: a save while a computer recorded held the interrupts past what USB audio takes. Near-diff (patch) into `base/device` and `base/bsp`; one test hunk by hand (`flash_slice_test.c`'s `nor` counters, our model has `lag` and `sus_bit` beside them). The card's hunk (`lib/cards/card.c`) is n/a. `app.h`'s note on the windows says 0.25 ms and the page programs. **Its cost**: `fl_erase_window_ram` +502 B of RAM code (the windowed program inlined in the RAM window), so free SRAM 33,560 -> 33,080 B. **Measured on unit 1** (2026-12-09), the computer recording the ten channels while a project played and was saved 12 times, read from `app_log`'s new `usb in` line (the input's own counters, added for it: `plat_usb_audio_stats`): `main` with that line, **168 packets missed and 34 dropped ring-full** (a control of 30 s with no save: 0 and 1), the longest tick gap 2,142 us; this branch, **0 and 0**, the gap 331 us. The longest erase's windows summed 18,956 -> 27,142 us (119 windows, was 19): a save takes a few ms longer a sector |

### Not taken, with the reason

- **The card build** (above): LOOM's `f4d19e7`..`9190d7a` card commits (the streams, the packed copies, the pages,
  `card_stat.py`, `tests/card`), fm1-base's `1bc25d6`, `8072406`, `c794f4f`, `9c3ac01`, `0317fde`, `e1e8434`,
  `7f5e398`, `1363a1f`, `932aab5`, `83bc038`, `dade5db`, `5628c69`, `25d031f`, `6bf942f`, `f9aadce`, `323fdc1`,
  `1ea9335`, `c31b97e`, `585315b`, `76023bf`, `a33a5ea`, `f5b6bef`..`3b68617`, `f6aa0cc`, and **the hooks they made**:
  `fc1448c` (`APP_BACKUP_ELSEWHERE`, the card build's projects on the card), `ed5e9b6` (`APP_BLIT_GAP`, refills between
  a frame's strips), `f65d3f0` (a host script's 255-byte card path). Each is inert without the card build; left out
  with it. Revisit when card samples are wanted.
- **`73d82d3`** (a slice hit again cuts its last hit), `0f14574`, `6507159`, `1445e4f` and the rest of tulle's: the
  slice and tulle engines are not here ("Sound engines are curated here, not synced"). Revisit if one is brought in.
- **`e6c32c4`** (`build.sh --dev`: no Bluetooth, the screen mirrored): our build is Make, and the mirror is out of
  scope. n/a.
- LOOM's `base` pointer bumps (`7e05a53`, `04ccfcc`, `2c7437e`, `63d6f2f`, `5f8fb19`, `8f66782`'s) and the handoff
  notes: fm1-base's commits are read on their own, above.

### What the round cost and passed

`make build` against `main` `8039d2bb`: **image 581,288 -> 582,328 B (+1,040)**, and 582,424 B with `app_log`'s `usb in` line (+96, the unit check's), free SRAM **33,560 -> 33,080 B (-480)**:
RAM code 32,436 -> 32,936 B (`fl_erase_window_ram` +502), `.data+.bss` 101,176 -> 101,156 B (the backlight's state
gone); main stack 7,288 -> 7,348 of 12,288 B, the interrupt's 3,848 -> 3,852 of 5,120 B; every firmware check passes.
By symbol: `fl_write_sliced` +304, `ota_prog` +266, `fl_write` -294,
`pedal_set` +268, `synth_choke_all` +98, `key_in` +90, the backlight -167. `dsp_hash`: **717 cases, 0 differ or gone, 0 new**.
`make test` passes (with `res_test`'s stub; before it, `res` failed to compile), `make check` passes, `make test-base`
passes (**123 of 123**, as before). Nothing here changes what a project holds, so no store migration.

## Round 2026-12-11: LOOM's v0.30, the "Both builds" five — REC's tap latch, CLEAR STEP, a kit's notes 36-46, the conductor's keys-to

Ranges read: LOOM `9190d7a..d07959ab` (**52 commits**). `9190d7a` is the 2026-12-09 round's marker; `d07959ab` is
`v0.30`, which upstream tagged on 2026-12-10 (`git ls-remote` says so; this clone's own `v0.30` tag was made at
`9190d7a`, and the fetch would not move it — which is why the release's notes were ahead of the marker). **Of the 47
commits the round does not take, 44 are the card build** (LOOM-8 SD: the SD card's samples and streams, the packed
copies, SFZ instruments, the card pages, the Voices page — with its two fm1-base bumps, `a36e5c42` and `d07959ab`, its
two site pages, `768a48f2` and `bfbcc56a`, and its two release-workflow commits, `0e7de91b` and `e0184b46`) and **three
are the diagnostics out of upstream's release builds**, `1fb9573a` with its BUILDING.md paragraphs `c2b39b0c` and
`1790828d` — both skipped, for their own reasons below. **The other five are the release's "Both builds" list**, read
commit by commit and taken here. **Not
read, and not classified:** `d07959ab..20ede673` (upstream's last day: LOOM-8 SD's `/samples` folder and backups, and
`75130f69`'s site, README and manual copy — patterns up to 256 steps, 176 factory presets), the new fm1-base range
`c191340..cf3ad9c` and felucca-bsp `34a15b9..eb01a61`, of which only the commit subjects were read. They are the next
check's first items.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| `7f53fee3` | **REC tapped while playing latches recording** (#56): a tap under 400 ms keeps recording on until REC again, held longer it records only while held, as before; and **a held step's SEL list has CLEAR STEP** (#60), clearing the held steps' notes and locks, with the list opening on the action used last so clearing twice is hold, SEL, SEL | **taken**, close to upstream (control rate) | Our `rec_down`/`rec_up`/`rec_tap`/`rec_held`/`rec_latched` and `REC_TAP_MS` are upstream's shape, so `rec_up`'s latch is upstream's code; `rec_tap` (stopped) is untouched. `step_clear_held` is upstream's, adapted to this tree's names only: `ui.in.held`/`held_used` for `ui.held`/`held_used`, `list_named` in place of `list_add(ACTION_NAME[..])`, `tpat(trk)`/`cur_pat` as every held-step edit here reads them; `A_CLEAR_STEP` is appended to the action table and the REC help card's two lines are upstream's. `held_act` keeps the row as upstream does (until power off; not the held step's REMOVE rows). **An adaptation, because upstream's latch alone is a regression here:** a tap latches only if the press did nothing else — `rec_use` for a panel key or a knob under REC, and the sequencer's own `rec_notes` (`seq/seq.c`, set in `rec_write`, cleared when a take starts) for a note recorded from MIDI, which the UI never sees. Upstream latches any release under 400 ms, so a quick punch-in's take ran on and, in REPLACE, the steps it passed were erased (a MIDI punch-in likewise: the note records inside the sequencer). **CLEAR STEP's own two:** it clears the step's own note lanes as well (a kit step's tune, a sound's own velocity and hit settings, through `pattern.c`'s `step_clear_notes`; the random player's pool lane is the pattern's and stays) — on this tree a sound put back on the cleared step otherwise played at its old tune and velocity — and it writes no step where there is no page (`pat_has`), so a clear on an empty step of an unallocated quarter takes none (upstream's `pat_stw` would; verified with `expect pagesfree`). Tests: `tests/scenarios/reclatch.xy` — upstream's, plus `expect lane 2 1 e1 0` so the locks half is checked, the REPLACE punch-in case, the kit's note lanes and the page — and `expect rec` in `app/host.c` (the live flag). Six list selections became `row` names, where the new first row moved them or a clamped count only reached them by luck: `edits.xy`'s COPY STEP, PASTE STEP, PASTE LOCKS ONLY and CLEAR LOCKS, `heldsteplist.xy`'s CLEAR LOCKS, and this scenario's own CLEAR STEP. On `main` `reclatch.xy` fails from its first `expect rec` on (there is no such expect), never reaches a CLEAR STEP (`row CLEAR STEP` is not in the list) and leaves the e1 lock; each case added here fails without its fix (the REPLACE punch-in without `rec_use`, the MIDI punch-in without `rec_notes`, the note lanes without `step_clear_notes`, the page without `pat_has`, the tap's copy without the drop) |
| `66d7d811`, `ea93e7bb` | **Kit tracks: MIDI notes 36-46 (C1 up), in and out.** A kit's black keys 1 to 11 are notes 36 to 46 both ways; before, they went out on GM drum notes (36, 38, 42, ...) and only notes 1 to 11 played them from MIDI in, so a drum controller or LOOM-8's own output played nothing. Other notes do nothing on a kit | **taken** | `KIT_NOTE0` in `seq/pattern.h`; `seq.c`'s `GM_DRUM` table and its six uses are upstream's lines (a hit's on and off, its key's release, `keys_all_off`, `keys_let_go`, a held key that turned synth); `engine.c`'s `midi_in` converts a kit's note by the committed kind (`ppar[t][TP_ENGINE]`, which the sequencer's `is_drum` reads; upstream reads its engine's view, here `epar`, which a saved lock on ENGINE moves on a kit, so 36 went in as a synth note the kit dropped); `midicc.c`'s `key_midi` converts as upstream does, its guard at `note < 1 || note > NDRUM` already there. **n/a:** `app/render.c`'s and `app/web/export/index.html`'s hunks — this tree has neither a song-to-MIDI render nor that page. Upstream's own tests are ported: `tests/scenarios/kitmidiin.xy` and `seq_test.c`'s two cases (the kick goes out as 36, key 11 as 46; its "GM 36" comments say note 36). Beside them, `tests/scenarios/kitnotes.xy` (new) covers the out half (key 2 is 37, key 11 is 46), the step record (36 writes key 1, 40 key 5, note 4 nothing) and the kind switches. The manual's channel paragraph carries upstream's sentence (notes 36 to 46 play the eleven keys, in and out; other notes do nothing on a kit) — a change a user's controller mapping sees. **The identity model (option A of the gate's three, over a cheaper half that left stuck notes reachable and an out-only port):** upstream maps a note by the kind the track has now, so a note's identity could change between its press and its release. Here (1) a note's release ends what its press played: `engine.c`'s `kit_held[]`, 11 bits a track (only 36-46 can be a kit's key; 16 B), is set at a kit's press and cleared at a synth's press of the same note, a release with its bit set is the kit key's whatever the kind is by then, and on a kit a release without it is dropped — before, a synth's note-off of 1 to 11 reached `key_in`'s drum branch and let go kit key 1 to 11. (2) The kind change itself (`midi_kind`, from `apply_param`'s and `apply_all`'s engine writes, in the interrupt, never guessed from an incoming note: a first MIDI note must not release a key held on the panel) empties that set and queues `seq_key_kind`: `seq.c`'s `keys_kind` ends the track's take's held notes where they are (their `rec_note[]` slots: read by the new kind, a release would lengthen or end another note) and lets the keys go (`keys_all_off`). (3) A kit hit's pending OFF_DRUM no longer ends a later note of the same MIDI value (a synth's after a kind change, or the same sound again from another step or a key): `midi_on` marks it `OFF_NO_MIDI`, as it already zeroes an OFF_NOTE's; its sound still ends. GM's table had this hazard too (36 was its kick). (4) `midicc.c`'s `chord_del(raw)` — the memory is keyed by the note that came in, so a track turned kit or synth between press and release still lets go of what it remembered (upstream passes the converted key). Tests: `tests/scenarios/kitkind.xy` (new: a lock on ENGINE on every step of a kit, then 36 still plays key 1; a note held in a take through a kind change leaves no slot, `expect recheld`, a new host expect; a synth's note held through the switch to kit does not release the kit's key of the same number), `seq_test.c`'s OFF_DRUM case, and `kitnotes.xy`'s `keysheld 0` after each switch and the stale C not written after a switch then a play. Each fails without its fix (`epar` back, `seq_key_all_off` back, the drop removed, `OFF_NO_MIDI` not set, `chord_del(note)` back) |
| `7c411e07` (PR #58, merge `4c4cc028`) | **The conductor's Engine page: "keys to" top right, under "chords from" when a Follow source is set** — it overlapped the chord's tones (thanks kallanreed) | **taken**, the one hunk | This tree's normal-type layout was upstream's pre-fix one — the active chord's tones right-aligned at y 44, "keys to" at 48 — so the defect was ours too, and `src ? 20 : 6` fixes it as upstream fixes theirs. Large type is gone in this tree (`pages.c`'s `large_type()` returns 0), so `brain_large` is not a layout to check. `brain.xy` gains the case (a Follow source, an active chord and "keys to" set): the layout audit finds three overlaps on the code before this commit and none after — neither `brain.xy` before it nor the generic sweep turned "keys to" on, so the page had no test at all |

### Not taken, with the reason

- **The card build's 44 commits in the range** (`74d28c80` .. `d07959ab`, the `main-sfz` merges among them, and the
  fm1-base bumps, site pages and release-workflow commits named above): LOOM-8 SD is not built here (no `FM1B_SD`,
  nothing vendored), as the 2026-12-09 round settled; the two base bumps belong to the unread fm1-base range and are
  read with it. Revisit when the owner wants card samples.
- **`1fb9573a`, `c2b39b0c`, `1790828d`** (the diagnostics out of a release build, `LOOM_DIAG`, and its BUILDING.md
  paragraphs): this tree has no `LOOM_DIAG` and no release pipeline of upstream's kind — its build is Make with the
  checks every firmware runs (`make build`'s stack, sink and register checks), and `app_log`'s development lines ride
  the same image. Revisit if a release build with the diagnostics left out is wanted here.

### What the round cost and passed

`make build`: **image 590,864 -> 592,076 B (+1,212)**, `build` **03DC9CBB -> 2B138C47**. **SRAM +32 B**, the kit's
notes' identity (`midi_kit`, `kit_held`): RAM code 40,180 B, `.data+.bss` 101,212 -> 101,244 B, pool 323,608 B, free
SRAM 24,216 -> 24,184 B (8,192 kept spare); the main stack 7,348 of 12,288 B and the interrupt's 4,876 of 5,888 B
(+8); every firmware check passes, CPU1's stack 1,964 of 2,560 B. `dsp_hash`: **749 cases, 0 differ or are gone, 0
new** (no DSP is touched). `make test` passes (**322**), `make check` clean. `make test-base`
not run: nothing under `base/` or `base/bsp/` changes. Nothing here changes what a project holds — CLEAR STEP writes
steps and lanes as a step's own notes and CLEAR LOCKS already do — so no store migration. On unit 1 (2026-12-11): long_exp and rainysunday ran clean
within the session's drift, and notes 36-46 played the kit by ear (the workspace memo has the run).

## Round 2026-12-12: LOOM's v0.31-v0.34 — SEL submenus, the arp on the beat, CC 113-116; the boot guard, the USB host's hub; LLVM 23.1.7-3

Ranges read: LOOM `d07959ab..fd3b7854` (**59 commits**, `v0.34`), fm1-base `c191340..f5e3afd` (**84**, merges
included), felucca-bsp `34a15b9..135fe4b` (**20**). As in the last two rounds most of it is **the card build** (LOOM-8 SD:
the USB drive as the card, the sector cache, card voices, the installer; fm1-base's `lib/cards`, SD, `usb_drive`,
`plat_sd_cache`, the drive's bench; the BSP's host mass storage), skipped whole for the same reason; then fm1-base's
Wi-Fi, JANK and USB network legs, the companion's hooks and the Bluetooth remote, none built here. What is left was read
commit by commit. Branch `sync-2026-12-12`.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| LOOM `fdd2817d` | Releases built with pi32v2 LLVM **23.1.7-3** (two wrong-code fixes: register pairs spilled beside the frame base) | **taken**, our own pin moved | `tools/fetch_llvm_toolchain.sh` (the macOS arm64 package's SHA256), the Makefile, `build.sh`, `setup.sh`, BUILDING.md. Build `A93EF2DA` against `3F850B5B`: image 593,040 -> 591,520 B, RAM code -56 B, free SRAM +64 B; every firmware check passes; `tools/loop_census.py`'s listed loops the same within a few instructions (1,705 -> 1,704). No unit load comparison |
| LOOM `61d9f9ab` | **The arp on the beat's grid**: a rate changed moves to the new rate's next line at once; a held arp at PLAY onto the beat | **taken; rebuilt in this tree's tick grid** | Our arp already places a phrase's points from step 1 (`arp_align`), so the first note and an early key were right. Missing: a rate change (`arp_pos + P` from the old rate's point stayed off the beat for good). `arp_regrid` (the first point at least `least` away), `player_t.arp_sp` watched in `players_follow_par`, `seq_until_event` waking for it (else the move waited for the old note's stretch); a note due in 3 ms plays first. **At PLAY a held phrase now goes onto the beat** (was: kept on its own clock, a choice of this tree's; upstream's user report is exactly that case). `seq_test`'s `t_arp_grid` is upstream's and fails on the tree before; `arp-start-stop` expects PLAY's downbeat now, `arpfast.xy`'s samples moved onto the new phase (wait 800 -> 945) |
| LOOM `defc1f40` (+ merge `64be317c`) | **CC 113-116 on any channel turn KNOB 1-4 of the page shown**: a parameter's knob takes the value as its CC would; elsewhere a change is a turn; never echoed | **taken**, upstream's code | 113-116 were mapped to nothing here. `pageknobs.xy` is upstream's, its knob's top at this tree's range (T2's KNOB 1 is 0..8); fails on the tree before. The manual says it |
| LOOM `cf8c86b7` | **OTHER CHANNELS** (#68): ignore MIDI on channels no track, FX or master is on | **taken** | `eng_midi_trk` 0xFF for none; `rsv[3]` bit 128 (free here), in `DEV_BITS3` as CC IN is. `otherch.xy` upstream's |
| LOOM `8965f3a1` | **SEL submenus**: PROJECTS and SETTINGS on every GLO page, each page's knobs one level down, rows that keep their places (dimmed with a reason), the Setup page out of GLO's row, renames (RANDOMIZE SOUND, RANDOMIZE T2 TO T8, SHOW MODULATION, NOTES OUT, LOOP THROWS' values, OTHER CHANNELS' "play selected") | **taken** (in this round, not its own landing), close to upstream (merge-file, conflicts by hand) | SETTINGS here: USB PORT, **AUDIO TO** (ours, Setup's fourth knob, now a row; its two-line hints one line in the footer), USB AUDIO, BLUETOOTH (no BT AUDIO row: AUDIO TO chooses Bluetooth), MIDI, SCREEN (no LARGE TYPE: gone here), PLAYING, ADVANCED (debug builds: the Debug page's knobs; **no CPU, no CORES**: the rated clock), VERSION. PROJECTS also stays on HOME's list, where this tree's projects were. The slot pages on GLO list the catalog, then their knobs. Lost with the Setup page: its status at a glance and `expect setuprow`. `row`/`rowval`/`norow`/`expect rowval` look inside submenus; `setuptempo.xy` removed (TEMPO left the settings, as upstream); `pageknobs.xy`'s Setup turn case dropped as upstream's was, so the turn path has no scenario now. Device tools reach SETTINGS through `settings(row)` (`measure_load.sh`, `device_load.py`, `song_video.py`), not yet run on a unit |
| LOOM `2456c372`, `e62a379a`, `2f2f5864`'s `list_first`, `57ad42cc`'s page names, `5dc75f90` | EDIT's list in one order (ENGINE first; a kit's drum first, then the kit; the sound's actions in a section); USB PORT standard / host; **pages renamed Play -> Notes, Play 2 -> Output, Steps 2 -> Feel** | **taken** | `2f2f5864`'s sample row is n/a (no engine here has a sample or instrument knob); `57ad42cc`'s card hunks n/a. Scenarios and the manual follow |
| fm1-base `f5e3afd` | **The boot guard's words taken only as this build could have left them**: two builds installed in turn without a power-off read each other's magic as a count and went to the chip's update mode | **taken** (the defect is ours: our guard was the pre-fix code) | `device/bootguard.h`, `tests/bootguard_test.c` (`bootguard`) |
| fm1-base `6b17864` (+ merge `3b8c079`) | **Flash windows wait for the second core's job** (`cpu2_flash_wait` in `FM1_FLASH_ENTER` and `st_read`): a window turns the XIP off under a CPU1 job running from flash | **taken** | Our `FM1_FLASH_ENTER` is the backlight's relight (round 2026-12-07): the wait goes before it |
| fm1-base `a0acc9c` (+ merge `ab0d05c`) | TRS MIDI in: **a byte the DMA's count missed is found** (a last note-off or Stop hung) | **taken** | Clean; `trs` passes |
| fm1-base `2fef3b7`, `be20924` (merge `bbd3347`) | **The battery's slow average** moves on any step and rests on the reading (`device/batt_filter.h`) | **taken** (ours stalled up to 15 counts away) | `batt-filter` |
| fm1-base `3221b00` (+ merge `146c05c`) | The 64-bit multiply check takes `r1_r0` as the product's use | **taken** | Here the check is an error, so a false hit stops the build; `mul64-note` |
| fm1-base `2f03579` (flash half), felucca-bsp `b0f067d` (`FLS_SLICE_NOW`) | **Short windows only while a computer takes USB audio**: 0.2 ms then, 1 ms otherwise (at 0.2 an erase barely progresses); page programs in windows only then | **taken** (an optimisation: a save holds the main loop less) | `usb_audio_taken()` (`uac.alt`); `app.h`'s note says it. Left out: `plat_data_erase_begin/_more` and `fl_erase_stepped_end` (the card's stepped erase: no caller). Not measured on a unit |
| fm1-base `779f78e`, `6af2083` (their log halves) | The crash line's **emu, dbg and psr**; a **reset sources** line (why this boot) | **taken** | The card halves n/a. Image +336 B |
| felucca-bsp `90fca9d` | **A CPU1 fault told apart**: CPU0 waits up to 200 us for CPU1 to count its own before calling it CPU0's | **taken** | CPU1 renders here |
| felucca-bsp `34cfa18` (+ `bddc315`; fm1-base `1c29f73`), with the host as at `135fe4b` | **The USB host**: two devices behind a hub (`FELUCCA_USB_HOST_DEVS`, 1 by default), the configuration buffer 320 -> **512 B** (a Digitone II's is 328 B; its IN endpoint was cut), slow devices behind a hub reset again | **taken** (the host is built here) | Upstream rebased it on the host's mass storage (`FELUCCA_USB_HOST_MSC`, unset: inert) and added `FELUCCA_USB_HOST_RAW`, which **we now set to 0 in `unity.c`** in place of our deletion of the raw input. `usb_host.c`, `usb_host_desc.h`, the test and NOTICE as upstream's; `usb.c` merged (its `FELUCCA_SX_SEND_HOOK`, `cd8d138`, inert). `.data+.bss` +192 B. `bsp-usb-host` passes every mode |

### Not taken, with the reason

- **The card build** in all three ranges (LOOM's 27 SD commits and their bumps `775cd7bc`, `4ff3fdba`'s card half,
  `9640f43a`'s; fm1-base's `lib/cards`, SD, `usb_drive`, `plat_sd_cache`, card files and their tools; the BSP's host
  mass storage beyond what `34cfa18` sits on). Revisit when card samples are wanted.
- **felucca-bsp `7211762`, `b463e7d`** (the FM-1 panel's whole setup, in the loader too): taken in `d6a3d574` by
  mistake and backed out in `6a2dcbd8`; this tree builds without `lcd_panel`, the to-do's panel
  row. Revisit with that row.
- **fm1-base `a214ed5`** (backup: objects out of reach left out, a restore refused when the pool has no room): its
  reason is the card's projects (`APP_BACKUP_ELSEWHERE`, not here), and its refusal is the opposite of this tree's
  pooled restore, which erases nothing ahead (`rs_rewrite`). Its `bu_end(1)` (a failed backup ends with a status, not
  silence) would be ours too; revisit with the backup tool's next change. The restore's half came with one project by
  itself (round 2026-12-24, the second); the card's half stays out.
- **fm1-base `b533579`** (`fm1.toml os`: chosen o2 units at -Os): the o2 units here are the DSP and the sequencer. Revisit when
  the slot is short and an o2 unit is not.
- **fm1-base `3fd355f`** (`plat_usb_alive`), **felucca-bsp `283b807`** (`fm1_an.lit`), **`af4edf1`** (hwtest's link):
  no caller here.
- **fm1-base's Wi-Fi, JANK, USB network** (`13c7b41`, `1c579ee`, `3e17f89` and its commits), **the companion**
  (`bdbd541`, `9ba02ef` and theirs), **the Bluetooth remote** (`1185452`, `9cff0e7`, `9aeef8f`, `39177d28`, `788c68ce`),
  **`82be9da`** (the mirror's keys), **`654ad88`** (the build image's digest), **`8e4f2bd`** (the backup page's unnamed
  section): not built here.
- **LOOM `c6c43136`, `fd78fd64`** (`LOOM_TRACE`): this tree has no `LOOM_TRACE`. **`9c48903f`, `fd3b7854`** (slice's
  PLAY MODE), **`57052f94`, `199b8015`** (the samples page), **`4a6452b8`** (a file name's knob label): not here.
  **`75130f69`, `11a1e0af`, `d9a5b857`** (site, export page, credits): n/a.

### What the round cost and passed

`make build` against `main` `e6c8d7b6` (`3F850B5B`): **image 593,040 -> 592,528 B (-512)** — LLVM -1,520, the base and
BSP +324, the three LOOM ports and the SEL lists +348, the log lines +336 — RAM code 39,512 -> 39,456 B, `.data+.bss`
101,412 -> 101,484 B (the USB configuration buffer +192), **free SRAM 24,608 -> 24,592 B**; build `8BAC2088`; every
firmware check passes. `make test` passes (**336**), `make test-base` (**126**, +3: `bootguard`, `batt-filter`,
`mul64-note`), the BSP's own board, loader screen, flash and USB host suites, `make check` clean. No DSP is touched.
Nothing changes what a project holds (OTHER CHANNELS is the FM-1's setting, in `rsv[3]`'s free bit 128), so no store
migration. Not on a unit yet.

## Round 2026-12-13: the conductor's chord kept across a scene's bar lines in a song

Ranges read: LOOM `fd3b7854..b0f7e9c7` (**2 commits**), fm1-base `f5e3afd..a62027d` (**1**), felucca-bsp
`135fe4b..origin/main` (**none**: the BSP's head is the marker already). All but one of the three is the card build
(LOOM's samples page, fm1-base's card files), skipped whole for the same reason as the last four rounds. Branch
`sync-2026-12-13`.

### Taken

| Sha | What upstream did | Decision | Adaptations and verification |
|---|---|---|---|
| LOOM `397436b2` | **A song keeps the conductor's chord across the bar lines of a scene**: every bar line re-read the scene, key, scale and chord too, so a chord longer than a bar was lost; they are read now only when playback starts or the scene changes | **taken** (the defect is ours: our `bar_end` read the scene at every bar line the song decided on) | `app/seq/seq.c` `scene_read(..., int harmony)`, upstream's code: `bar_end` passes `start || scene_now != s->scene`, the cued scene (`req_scene`) always `1`. `app/host.c` takes upstream's `expect sounding` (the selected track's lowest note on, from `player[].sent`), which the scenario asks with; `expect degree` is this tree's `conddeg`, so `songchord.xy` uses ours. The scenario is upstream's, with this tree's song start (HOME + PLAY, as `homesong.xy`) and a `scenedef` of ten patterns. It fails on `main` at the second bar line of the song (`conddeg` 5 -> 0 and `sounding` 69 -> 60) and passes here |

### Not taken, with the reason

- **LOOM `b0f7e9c7`** (the card samples page: a copy's progress in sight with its speed and the time left; a slow copy
  asked first) and **fm1-base `a62027d`** (card files: a request asked twice answered twice, a folder's files listed
  twice when the FM-1 was busy): the card build, which is not here (`app/web/card_samples`, `web/fm1files.js`,
  `tools/fm1_files.py`: none of them in this tree). Revisit when card samples are wanted.

### What the round cost and passed

`make build` against `main` `d0b1016f` (`0ADAC986`): **image 597,340 -> 597,356 B (+16)** — the harmony test and its
branch, RAM code 39,456 B and `.data+.bss` 111,260 B unchanged, **free SRAM 5,216 B** unchanged; build `D2B3BA05`;
every firmware check passes. `make test` passes (**345**, +1: `scenario-songchord`), `make test-base` (**126**), `make
check` clean. No DSP is touched, and nothing changes what a project holds (a scene keeps its key, scale and degree as
before), so no store migration. Not on a unit yet.

## Round 2026-12-14 — MIDI clocks, rolled chords, step labels and UI flash

**Review complete, v0.35 partially ported** (merge `e1ef0848`). The five sequencer changes below were wanted and
are ported, in `main` since the merge `de43915c` (2026-12-16); the rest are deferred or skipped below. The port plans track their dependencies,
local adaptations and acceptance tests. The [to-do list](../reson8/TODO.md) tracks each separately.

Reviewed LOOM `b0f7e9c7..3a83d535` (six commits) on `sync-2026-12-14` from `cbcf2084`. The fetched heads of
fm1-base (`a62027d`) and felucca-bsp (`135fe4b`) have no new commits. No gitlinks changed. Paths below are the
same as LOOM's unless given explicitly.

### Taken

| Source | Change here | Evidence |
|---|---|---|
| LOOM `3aacb093` | `app/engine.c`, `app/seq/seq.{c,h}` use `plat_midi_in_from()` at the existing drain. The first clock tick selects a port, including while ticks are still pending. Ignore other clocks and their Start, Continue and Stop until the existing half-second timeout. | Upstream's `t_ext_two` in `tests/host/seq_test.c` failed the tempo check with both clocks admitted. Added a pending-tick case and `tests/scenarios/clockports.xy` through USB, TRS and BLE. |
| LOOM `3aacb093` | `arp_again` can correct the first sounding note of a rolled chord. Keep this tree's tick grid, stereo side and `off[]` deadline. Take the remaining gate from the sounding entry before releasing it, with no second look-ahead adjustment. | Upstream's `t_arp_roll` failed the note order on the original sequencer. Checks 10 and 68 ms gaps, simultaneous keys, gate, transport running and stopped, and played order. |
| LOOM `3aacb093`, `36f5f59e` | `app/pages.c` and `app/ui.c` show the step number or count while its knobs are active. The latched editors keep their selection tag. PAT LEN distinguishes pattern length from note length. Feel's lock smoothing is RAMP. REC's settings have their own tag and no page dots, including in the reader. | `app/host.c` distinguishes the page, title and tag. Scenarios `barsteps`, `multistep`, `latch` and `recknob`, plus `docs/MANUAL.md`. |
| LOOM `3aacb093` | `build.sh` → `tools/build.sh`, `tools/size_fns.py`, and the native LLVM path in `base/tools/build.py`. Pass the machine outliner flag only for `unity.pass.ll`. Give every definition outside the existing main-loop selection `nooutline`. Disable the default flag if the IR pass is bypassed. Include the two new sequencer helpers in COLD. | On `cbcf2084` the outliner alone took the image from 597,356 to 594,168 B (−3,188 B). In the final unity IR 953 definitions were eligible and 1,560 protected. All 379 original callers of outlined routines in the disassembly were eligible, none in the interrupt reachability set. |

### What the held-step editors cost

Native pi32v2 LLVM 23.1.7-3, `make build` on both revisions with the same outliner settings. The last column keeps
`key_down`, `key_up`, `button_up` and `draw_header` out of their callers with `noinline`. The original column comes
from the latch checkpoints.

| Linked firmware, bytes | Original | UI outliner | UI outliner and four separate functions |
|---|---:|---:|---:|
| Before latch `76eccd44` | 595,084 | 591,872 | 591,488 |
| Latch merge `fd703f60` | 597,272 | 594,088 | 593,528 |
| Cost of latch | +2,188 | +2,216 | +2,040 |

The four changes save 560 B at the merge. Of that, 384 B was available before the merge, leaving **176 B**
attributable to the latch changes. The latch still costs 32 B of SRAM. With outlining, `input` grew by 364 B
across the merge. `ed_check` (194 B), `ed_end` (120 B) and `ed_open` (98 B) already had separate bodies.
Forcing the remaining inlined editor helpers out as a group grew linked `.text` by 108 B. Forcing the four
selection readers inline grew it by 548 B. Kept the four large functions separate and left the small ones to LLVM.

On the final sync the same four annotations save **520 B** of linked `.text`. For this comparison, recompile
`unity.pass.ll` with only the four `noinline` attributes removed and relink against the same objects. Repeating
the link without that edit reproduced the firmware ELF byte for byte. The 520 B is included in the net saving below.

### Wanted sequencer ports still open

| Source | Deferred at the merge | Planned work |
|---|---|---|
| `3aacb093` | PASTE STEP replaced the target here. Ported on `loom-v035-seq` (`a66f0436`; below); in `main` (`de43915c`). | 1. Additive paste with local lock compatibility and latched selections. |
| `3aacb093` | OCT nudges held steps. LOOM uses a single undo snapshot during moves. | Ported on `loom-v035-seq` (`bd1f04bd`; below): 2. Move and nudge, in `main` (`de43915c`). |
| `3aacb093` | Whole-pattern SEL rotation only. The lock fix past step 64 is here in `rotate_lanes`, tested by `longpat.xy`. | Ported on `loom-v035-seq` (`969f1959`; below): 3. Rotate on Feel K3, including one drum; `rotate_lanes` and `act_rotate` are gone, SEL's ROTATE goes through the same machinery. Merge is the owner's. |
| `3aacb093` | REC K3 already sets QUANT. Feel still has QUANT on K1. | Ported on `loom-v035-seq` (`59f1d81c`; below): 4. Quantize and Feel, the controls with plan 3 and the tests here; in `main` (`de43915c`). |
| `3aacb093`, `d1e649ee` | No independent drum lengths or new lane in this build. | Ported on `loom-v035-seq` (`719f2208`; below): 5. Drum lengths with grid, storage, undo and live MIDI; the 320 MHz kit trial is open. Merge is the owner's. |

### Additive PASTE STEP

Plan 1 of the v0.35 sequencer ports is ported on branch
`loom-v035-seq`, commit `a66f0436` against parent `1292b426`. In `main` since `de43915c`. No
device installation, publishing or migration.

**Source.** LOOM `v0.35` (`d1e649ee`), the feature hunked from `3aacb093`: `lane_val` in
`app/seq/pattern.{c,h}`; `tp_dkey` in `app/dsp/synth.h`; `step_val_put`, `step_vals_off`, `step_locks_add`, `step_add`
and `act_paste`'s ordinary `CK_STEP` arm in `app/ui.c`; the additive cases of `edits.xy` and `stepmove.xy`; the
manual's two paste gestures.

**Path adaptations.**
- `step_vals_off` split into itself and `step_hit_off`: adding a missing drum clears only that sound's velocity, pitch
  and hit overrides, so the destination's own key locks survive for `step_locks_add` to read (the tag cleared them
  first). `edits.xy` pastes a hat onto a kick holding a hat decay lock and expects the destination decay plus the
  source's second-bank lock.
- `step_locks_add` applies this tree's `lock_portable` and `lock_range`: a lock crosses tracks only where its knob
  means the same, and its value is clamped there. Note lanes are copied as they are, as `paste_steps` did.
- The merge is one fresh `U_PAT` stage (`undo_pat(..., 0)`, never joined) after a read-only preflight; the source step
  is copied by value and the source, when it is one of the targets, is written last so every target reads it as it was.
- `step_add_fits` is the reusable capacity check. Its plan is a checked array (a dense kit's 96 locks plus a
  velocity lane is refused at the append, never written past `NLANE`), each lane once. It tracks the shared tune the
  merge writes as each empty target's first sound lands, so later sounds are planned against the value the commit
  will read; it keeps a split's temporary lane in the peak demand but not in the final undo image; and it counts the
  hit entries a lane or an undo stage does not hold -- plain or reclaimable by `hits_gc` -- rather than `hit_plain`
  alone. Pages the target quarters need are checked against `pat_pages_room`; lanes against the pool; the target
  pattern's lanes plus the lanes left at the end against `UNDO_LANES` (25). A failure refuses the whole command
  before `uh_open`, so `uh_open`'s redo drop and `hit_intern`'s `uh_drop_for_room` cannot run.
- The simulation runs outside any lock and `act_paste` holds none. Only pages are shared with interrupt context (a
  recording's `pat_stw`); lanes and hit records are the main loop's alone, so the preflight's verdict on them holds
  until the merge -- except for the pages of a target quarter that already has one: only quarters lacking a page are
  reserved (`qmask`), so a recording's write in that window can take a target's page when the pool is full and the
  page lies past the target's length; `step_add` then writes through `pat_stw` into `&scratch`, the frame then says
  `NO ROOM` (the patterns are full), the row completing as if `PASTED`. After the preflight, the pages the target quarters lack are reserved one `pat_stw` at a time (each
  atomic inside `pat_page_new`) before `uh_open`. A reservation that finds none gives back the quarters this command
  reserved, clears the failed allocation's banner and refuses the whole paste with `NO ROOM`; nothing is written and
  no stage is opened. That give-back is only the pool's: a reservation that reclaimed a page held past another
  pattern's length cannot return it (nor the donor's lanes `pat_page_new` cleared), and `pat_free_q`'s clear drops a
  step the recording wrote into a quarter this command had reserved. A host hook, `pastesteal N`, takes a page in
  that window so the refusal has a regression.
- Host test hooks: `expect smask T S BITS` (a kit step's sounds), `pagefill N` (step pages filled to the pool's
  full, each filled pattern 256 steps so none is a page past a length) and `pastesteal N` (pages taken after the
  preflight, before the reservation), beside the existing `lanefill`.
- Bar, pattern, locks-only and the local tap-to-paste path still use `paste_steps`; only the ordinary `CK_STEP` paste
  in `act_paste` merges.

**Build.** The branch merged with `main` (`f08a98ed`, carrying `2a56e3c1`'s SEL-exit contract) in merge `78f4baeb`,
then the `act_res` carry-over on top: build `C30A81C5`, image **597,724 B** of the 597,948 B slot (**224 B free**;
+260 B on the pre-merge candidate `65950A2A`'s 597,464 B and +3,516 B on the parent `1292b426` build `2ADBDD39`'s
594,208 B -- both differences are the merged tree's, `main`'s SEL-exit code included; the carry-over's own cost was
not built separately), RAM code 39,456 B, `.data+.bss` 111,276 B, free SRAM 5,200 B. Main stack 7,368 of 12,288 B,
interrupt 4,856 of 5,888 B and CPU1 1,924 of 2,560 B are unchanged. No DSP, clock, voltage, flash map or project
format change. What `2a56e3c1` asks of the additive branch is the carry-over: its three refusals -- no step held,
`step_add_fits`' and the page reservation that fails -- set `act_res = -1`, so each refusal keeps its row and the SEL
list it was picked from, while `STEP FULL` and `LOCKS FULL` still complete the row (the paste did apply); `sel_exits.xy`
and the refused rows in `condpaste`, `kitcopy`, `throwcopy`, `edits`, `barroom`, `modtrack`, `kits` and `projects`
pass with it.

**Results.** On the merged tree `make test` 349 passed, including `addpaste.xy` (empty target, duplicate pitch, a full
chord, the random player, same-step, cross-track locks, multiple targets with the source among them, held and in a
latched list, and `STEP FULL` completing the row), `edits.xy`'s additive and kit-hit cases, the new `addpaste_cap.xy`
(a dense kit's checked refusal, the evolving shared tune at two and one free lanes, a split's temporary lane at 24 to
25, a reclaimable hit entry with the table full, a page stolen in the preflight window with a redo pending and refused
before a stage opens, and each refusal keeping its row), the refusals in `undo_hits.xy` (a full hit pool and a
reusable record, a multi-target refusal with a prior edit's redo pending and its replay) and `undopages.xy` (no page
free, a full lane pool, and 25 lanes to 26, each with the source and targets checked and the redo replayed), every one
of those refusals asserting its list and row stay open. `sel_exits.xy`'s rows pass unchanged. `steppaste.xy`,
`steppaste_undo.xy`, `copylocks.xy` and `heldsteplist.xy` are unchanged and pass. All 765 DSP hashes match. `make
check` is clean; the lane-loops and lane-steps reviews list the new loops (trk exact, never a MOD lane; every lane
value through `LV`).

**Outstanding hardware checks.** The two acceptance gestures on a unit and their save/load: paste E onto G, hear G
and E with G's timing and velocity, undo once; paste a hat onto a kick and hear both sounds' own settings; the same
from a latched step list.

### Move and nudge

Plan 2 of the v0.35 sequencer ports is ported on branch
`loom-v035-seq`: `b84ada84` (the undo read) and `bd1f04bd` (the move), on parent `8e376924` (the merged tip with the
N = 8 flash map; build `05615726`). In `main` since `de43915c`. No device installation, publishing
or migration.

**Source.** LOOM `v0.35` (`d1e649ee`), the feature hunked from `3aacb093` with the tag's sign fixes: `smv`, `mv_begin`,
`mv_at`, `mv_put`, `mv_said`, `step_move`, `step_wipe`, `snap_step` and `step_back` (`app/ui.c`), the nudge page in
`step_knobs`/`step_knob`/`page_turn`/`knob_do`, `expect snudge` (`app/host.c`), the held-step help and footer, the
manual's move and nudge entries, and `stepmove.xy`, `bass.xy`'s nudge.

**Path adaptations and local changes.**
- **The undo.** LOOM keeps one snapshot (`undo.u.p`); here the move's original is the open `U_PAT` stage's raw image in
  `uh_buf`. `uh_open_body` (`app/undo.c`) returns it only for the newest stage, still `UH_OPEN`, with the exact key and
  size; `pat_stage` (`app/ui.c`) then checks its lane count, the 0xFF end mark and the zeroed tail before every read,
  and each reader (`snap_step`, `step_back`, `src_stage`, `mv_restore_lanes`) copies every value out before any lane,
  page or hit allocation can run (`uh_evict` compacts the buffer). Nothing keeps the pointer across events; a closed
  patch is never read. A move returned to zero ends with `uh_abort` (the open stage dropped, nothing to undo).
- **Rebuilt from the original and the total offset.** `mv_put` restores the target pattern from the stage (pages not
  there before freed, lanes as they were, the old and the new places' steps), wipes the origins, then adds the moved
  steps at the new place through `step_add_plan` -- plan 1's capacity check, run before each preview, with the pages
  reserved before the write. A refused turn restores the last valid preview and offset (the hit table too) and says
  `CAN'T MOVE`; the next turn continues from there. The source is read from the stage, so what a step passed over
  comes back whole before the moved notes are added.
- **The scope rule** (the brief's, against the tag): `step_add_core` and `mv_put` take the scope asked for even when the
  selected drum is the source's only hit. The tag's `kit_mask(st) == 1u << snd` widened that to `step_wipe` and every
  lock; here only the hit, its settings and its own locks from both parameter banks move, and a kick lock and a
  kit-wide lock stay at the source. `step_add` keeps its old signature over `src_live`; `step_src_t` (a step, its
  velocities, pitches and hits, and up to `NLANE` other locks) is what the plan and the writer both read, so the
  live source and the stage's are one path.
- **Keys and destinations are separate.** `smv.keys` holds the original physical keys (bits of the bar they were held
  on, `smv.base`); a release clears its own bit whatever bar the step shows. The display follows the first moved step
  and holds every moved step in its bar (`mv_follow`, upstream's `step_move`), and, as upstream's `KM_STEP` release
  (`app/ui.c:2615-2624` at the tag), a partial release keeps every moved step held and edited until the last original
  key is let go -- with or without an undo or redo earlier in the gesture, and after PASTE STEP every pasted step
  (fix round 4 dropped the local rule that a released key's step left the display). In the lock and trick editors the
  selection follows the moved steps; only keys still down start a move, a key tapped while moved steps are down is
  ignored, and no released key toggles a note. With every key up, OCT is bar navigation (a clamped turn leaves the
  latch, a bar change closes it).
- **The gesture's state has one lifetime.** A stage (`smv.on`, `copy`, `snd`, `pg`, `src`/`strk`/`spt`, `d`) is one
  open preview: `mv_begin` or `act_paste` opens it, `mv_stop` ends it mid-gesture. The gesture (`keys`, `set`, `base`,
  `first`, `d0`) lives from the first OCT or the paste to its end -- the last original key up, a fresh key down with
  none held, a bar change, `ed_end`, a load, an undo with no original key down -- where `mv_end`/`mv_forget` clears
  every field; `act_paste` starts from a cleared one. Mid-gesture only `do_undo` narrows it (`d` or `set`).
- **PASTE STEP is a copy preview** in the same machinery (`act_paste` sets `smv.copy`): OCT right after it moves only
  the paste, undo takes both.
- **The ends.** A preview ends (committed, `mv_end`) on the last key's release, any other edit (`undo_run`: the next
  stage is its own), undo, `undo_aside`, a bar change, `ed_end`, a project load (`after_load`) and a recording write
  (it too goes through `undo_run`, so a take opens its own stage and is kept).
- **NUDGE** is the held steps' second page (`ui.in.held_pg`, SELECT, only on an ordinary hold: not in the lock editor,
  not in the trick editor). `knob_do` saves the raw delta before `accel` and only K1's NUDGE reads it, so a fast turn
  is still a tick a click; page one keeps acceleration. The page resets on release, a context change and a bar
  change; the tag shows two dots and a NUDGE title row, the footer says `KNOB 1 nudge|SELECT page|WHITE length|OCT move`.
- A step number of three digits moves its lock dot left (`steps_cell`), so a 100+ number stays clear of it.
- Host: `expect snudge T S TICKS`; `expect smask` was plan 1's.
- `tests/host/lane_loops_test.py` lists the new loops (trk and pat exact, never a MOD lane).

**Build.** Build `01C62BB3`, image **602,584 B** of the 630,716 B slot (**28,132 B free**; +4,012 B on parent
`8e376924`'s 598,572 B), RAM code 39,456 B, `.data+.bss` 111,276 B, free SRAM 5,200 B (unchanged). Main stack 9,224
of 12,288 B (`uh_close > uh_diff > uh_run > memcpy`, reached now through `mv_end`), interrupt 4,856 of 5,888 B and CPU1
1,924 of 2,560 B (unchanged). No DSP, clock, voltage, flash map or project format change.

**Results.** Each new scenario fails on the parent tree (77, 21, 58 and 24 failing lines in `stepmove`, `stepmove_cap`,
`stepmove_edit` and `stepmove_end`, run on an archive of `8e376924`; `uh_open_body` is missing there, so
`undo_test.c` does not build) and passes here. `make test` 355 passed (351 + `stepmove`, `stepmove_cap`, `stepmove_edit` and `stepmove_end`), `make test-base` 126, `make check` clean, DSP hashes 765 of 765.
After review fix round 4 (one lifetime for the gesture's state, partial release as upstream): build `7A862EBC`,
image 602,704 B (28,012 B free), RAM unchanged, main stack 9,240 B; `make test` 356 passed (+ `stepmove_paste`),
`make check` clean, DSP hashes 765 of 765.
`stepmove.xy` covers the acceptance gesture (hold 16, OCT+ twice, step 18 in bar 2, 17 keeps its notes and locks, the
timing offset unchanged, SELECT and K1 nudge, the original key released without a toggle), 1 to last, 16 to 17, 64 to
65, 256 to 1, a short pattern, overlapping selections released in either order, a full chord crossed, an empty step
with locks, a missing drum, two drums on a step, the lone hat with a kick lock and a kit-wide lock, PASTE STEP then
OCT, one undo and redo including after a wrap, and `turn K1 3 10` / `-3 10` and both limits for NUDGE;
`stepmove_cap.xy`, a destination page and a lane refused with the last preview kept, continuing, reversing to zero
and undoing a completed move; `stepmove_edit.xy`, one key, two keys and a partial release in both editors, and OCT with
every key up (clamp keeps the latch, a bar change closes it); `stepmove_end.xy`, the ends above, and a partial release
after a move, both key orders and after a restart; `stepmove_paste.xy`, PASTE STEP then OCT alone and after a finished
gesture with an undo in it (the same steps held and edited). `undo_test.c` checks
`uh_open_body`'s refusals (a closed, swapped, undone or other-key stage, wrong sizes) and `uh_abort`. `bass.xy` and
`latch_closers.xy` are adapted; `multistep.xy` and `undo_guard.xy`, `undo_depth.xy`, `undopages.xy` pass unchanged.

**Outstanding hardware checks.** The acceptance gesture on a unit (hold 16 on a two-bar pattern, OCT+ twice, then
SELECT and K1) and its save and load; a move on a dense kit; the three-digit step numbers on the screen.

### Rotate

Plan 3 of the v0.35 sequencer ports is ported on branch
`loom-v035-seq`: `969f1959`, on parent `ffc1ad13` (build `7A862EBC`). In `main` since `de43915c`. No
device installation, publishing or migration.

**Source.** LOOM `v0.35` (`d1e649ee`), the feature hunked from `3aacb093` with the tag's sign fixes: `rot_snd`, `rot_key`,
`rot_now`, `rot_c`/`rot_k`, `pat_rotate`, `mv_end`'s count, `bar_knob`/`bar_knobs` (and the tag's `page_knobs` `P_BAR`
case, which is `bar_knobs` here), `expect rot` and `expect nsteps` (`app/host.c`; `expect smask` was plan 1's), and
`rotate.xy` whole. The tag's `list_steps` keeps whole-pattern ROTATE on kits, as here; its manual and controls table
(Feel: groove, gate, rotate, ramp) as in `docs/MANUAL.md`.

**Path adaptations and local changes.**
- **Plan 2's movement and history, not a snapshot.** ROTATE is a move whose set is every step of the pattern
  (`smv.rot`: `mv_n` is the pattern's length, `mv_is` true, `mv_at` wraps at the length, `d0` 0). `pat_rotate` opens the
  stage with `mv_begin`, then `mv_put(smv.d + d)` rebuilds the pattern from the open `U_PAT` stage and the total offset:
  a turn and its reverse restore the original notes and locks, one undo takes a turn. The tag's `act_rotate` and
  `rotate_lanes` (and the dead `A_ROT_FWD`/`A_ROT_BACK` rows) are removed; their `lane_loops_test.py` entries with them.
- **Capacity: proved equivalent, and refusals keep their shape.** `act_rotate` counted the pages the rotated steps need
  and the lanes, then moved; `mv_apply` runs `step_add_plan` (plan 1's check) per destination before its write, and a
  refused turn restores the last valid preview and offset (`mv_put`'s reset path), so the pattern, the lanes and the
  pool are as they were. A blank source (`src_has`: no notes, no locks) is passed over and a page-less origin is not
  allocated (`pat_has`), as `act_rotate`'s `any` did: sparse pages cost nothing and a rotation needs only the pages
  something lands on. The message is plan 2's `CAN'T MOVE` (`NO ROOM` or `clear locks first`), where `act_rotate` said
  `NO ROOM` / `NO LANE LEFT`. `A_ROTATE` still returns `AR_STAY` when `pat_rotate` returns 0 (it ends the empty stage with
  `mv_end`, so the history's cursor is as it was); the row stays open. `rotate_cap.xy` covers the first refusal at any
  length, in both directions, for pages (a page-less quarter, pool full) and for lanes (96 in use), by K3 and by SEL.
  `act_rotate`'s `n < 2` still does nothing and says nothing.
- **Lock scope on a kit.** Feel K3 on a kit moves the shown sound alone through plan 2's scope rule: its hit, its
  settings and its own locks from both parameter banks; the other sounds' locks and the kit-wide locks stay. SEL's ROTATE
  moves the entire kit (`pat_rotate(r, 0xFF)`), all locks with it. `rotate_kit.xy` is the 128-step case (hat, kick and
  kit-wide locks at 64, both hat banks), K3 and SEL, reversed, undone and redone.
- **A lane left with nothing is dropped, not kept at 255.** `rotate_lanes` wrote `LOCK_NONE` into the lane it left;
  the move's `step_vals_off` frees an empty lane: `longpat.xy` reads `-1` there, not `255`.
- **The count's state.** `rot_c` (committed offset) and `rot_k` (the pattern and sound it belongs to) are the tag's;
  the open preview's key `smv.rk` is new (a stage field), so the count is folded into the key it was turned on (`rot_fold`
  folds a whole-kit SEL rotation as the tag does, on the sound shown, `rot_open()`). `rot_c` wraps at the key's pattern
  length at the fold (a later length edit keeps the count modulo the old length). The knob's shown value is
  `rot_c + smv.d` only when that preview is the shown sound's. One uninterrupted turn is one stage; any end (below)
  folds `smv.d` into `rot_c` in the one place, `rot_fold`, called from `mv_stop` and `mv_end`; `pat_rotate` clears `rot_c`
  for another key, `after_load` clears it with the project. While recording (`!rot_now`) every click closes the previous
  stage and starts from the data as it is, so a hit between clicks survives. The count survives a length edit and the next
  turn starts from the pattern as edited.
- **Ends, as the tag's.** A step key held and let go, a bar change (OCT) and a page change between the Steps pages do not
  end a ROTATE turn (`!(smv.on && smv.rot)` guards at the key-down `mv_end`s, the two PASTE STEP release branches and the bar
  change; one turn, one undo: `rotate_end.xy`). Any edit does: a tapped step key, a move (`step_move` ends it first), a
  context change (`ed_end`), a load. An undo in the middle of a turn restores the pattern and the count to where the
  stage began; a redo, or an undo of a turn already closed, leaves the knob's count where it was (the tag's too).
- **SEL's ROTATE on a kit counts on the sound shown** as the tag does (`rot_open`): K3 then goes on from it; whole-kit
  moves are the SEL list's, the knob's own turns that sound alone. The count is kept inside the pattern's length at each fold.
- **No partial rotation.** After a `CAP_OK` plan every destination of a rotation is an origin wiped before the adds, so
  no step is full and the lanes are those planned; `pat_rotate` still treats an `ADD_*` result as a refusal (said,
  `AR_STAY`).
- **Feel's controls with it** (brief ruling R8): `bar_knobs`/`bar_knob`: K1 GROOVE, K2 GATE, K3 ROTATE (list closed) or
  QUANT (SEL list open: its row, edited with ALGORITHM; REC held has it too), K4 RAMP. The tag's list dedupe by name and
  value keeps GROOVE a single row between Steps and Feel. The manual's Feel paragraph, the SEL list's ROTATE row, the
  rotation quick-reference row and the controls table are updated; there is no help card for these knobs here.
- The rotation length was the pattern's (`tp_len`) until plan 5: a kit sound's own length since (`mv_len` and
  `rot_fold` through `snd_len`; "Drum lengths" below).
- Host: `expect rot N`, `expect nsteps T N`. `rotate.xy` presses OCT- with HOME for the undo (the tag's REC); the
  step the white key writes after `projnew` is note 60 here where the tag's scenario expects 67 (the MIDI note it
  played earlier), so that line reads 60.

**Build.** Build `CCBE8F9D`, image **602,572 B** of the 630,716 B slot (**28,144 B free**; -132 B on parent `ffc1ad13`'s
602,704 B), RAM code 39,456 B, `.data+.bss` 111,276 B, free SRAM 5,200 B (all unchanged). Main stack 8,052 of 12,288 B
(`uh_close > uh_diff > uh_run > memcpy`; 9,240 B before: `act_rotate`'s frame is gone), interrupt 4,856 of 5,888 B and CPU1
1,924 of 2,560 B (unchanged). No DSP, clock, voltage, flash map or project format change.

**Results.** Each new scenario fails on the parent's `ui.c`/`pages.c` (`rotate` 36 failing lines, `rotate_kit` 17,
`rotate_cap` 28, `rotate_end` 17; the host expects of this commit left in) and passes here. `make test` 360 passed (356 +
`rotate`, `rotate_kit`, `rotate_cap`, `rotate_end`), `make test-base` 126, `make check` clean, DSP hashes 765 of 765.
`rotate.xy` (the tag's whole): positive and negative turns, a full cycle, locks past step 64, a kit's sound alone
over the kicks and the snare with its own chance, another sound's own count, a turn during recording (the hit between
clicks survives), a length edit between turns, the count kept through a length change and a held step, a note added after
a turn undone alone, SEL then K3, another pattern from 0. `rotate_kit.xy`, `rotate_cap.xy` and `rotate_end.xy` as above
and: a key held and let go, a page left and come back to, another track and back, another project loaded with a turn
open, an undo mid-turn then a turn, and QUANT edited in the SEL list rotating nothing.

**Outstanding hardware checks.** K3 on a unit, melodic and on a kit (the hat against the kick, reverse to 0, undo once),
the click-to-click cost on a 256-step pattern (each click rebuilds the pattern from the stage; no host figure stands for
the device), and SEL's ROTATE on a kit.

### Quantize and Feel

Plan 4 of the v0.35 sequencer ports is ported on branch
`loom-v035-seq`: `59f1d81c`, on parent `87538728` (build `53F9F597`). In `main` since `de43915c`. No
device installation, publishing or migration.

**Source.** LOOM `v0.35` (`d1e649ee`), the feature hunked from `3aacb093`: `bar_knobs`/`bar_knob`, `rec_knob` and
`stepmove.xy`'s Feel block. The controls (Feel K1 GROOVE, K2 GATE, K3 ROTATE with the list closed or QUANT with it open,
K4 RAMP; REC held: CLICK, COUNT, QUANT, MODE) and the handler arrived with plan 3 (ruling R8), so this plan is the tests,
the manual and the audits; the one code change is below.

**Adaptations.**
- One value, three doors: REC K3 (`rec_knob`, which `knob_do` reaches before the page dispatch, so nothing rotates there),
  Feel's SEL row (`bar_knob` with `lst.open` set) and a recording (`rec_key_on` reads `tpat->quant`). Both knob paths go
  through `undo_keep` and the pattern's own undo (`undo_saved.xy`, unchanged).
- Tests: `recknob.xy` (REC held stopped, on Steps and on Feel while playing: tag, the four names, CLICK, COUNT, MODE,
  QUANT at 100, 90, 0, SEL's row and REC's knob reading each other, the release toggling nothing after a turn and latching
  after a plain hold, a latched trick editor under REC); `recquant.xy` (the same key at the same moment of the bar on
  three tracks with QUANT 0, 50 and 100: stored nudges -5, -2 and 0 ticks, kept over a save and a load);
  `barsteps.xy` (Steps K4 GROOVE and Feel K1 the same value; the SEL row QUANT, K3 ROTATE with the list closed);
  `stepmove.xy` (the tag's Feel block: GROOVE row 7, QUANT row 90 by `spin ALGO -10`). The tag's `HOME + REC` undo stays
  `HOME + OCT-` here.
- Code: the two key-down `mv_end` guards (`step_sel_key`, the key handler) read `!(smv.on && smv.rot)`, as an open
  ROTATE stage is the only thing they spare (plan 3 review N1). The one difference: after `mv_stop` (another edit, an undo
  mid-turn) leaves `smv.rot` set with `smv.on` 0, the next key down now runs `mv_end`, which closes no stage and clears the stale
  `smv` fields; the old guard left them to the next `mv_begin`'s memset. No scenario tells the two guards apart (`rotate_end.xy`'s last block reaches `mv_stop` through the groove knob and passes with
  either, since the stale fields never reach a move): the claim rests on this trace.
- Audit: `tests/scenarios/`, `tools/demos/` (they set QUANT by the `quant` command, no knob gesture), the reader's
  labels and `docs/MANUAL.md` named no old position (Feel K1 QUANT, K3 GROOVE) beyond what plan 3 changed; the manual gains
  the REC row in its controls table and the Feel list in the quantize FAQ.

**Build.** Build `8E362A99`, image **602,780 B** of the 630,716 B slot (**27,936 B free**; -4 B on `53F9F597`'s 602,784 B),
RAM code 39,456 B, `.data+.bss` 111,276 B, free SRAM 5,200 B (unchanged). Main stack 8,052 of 12,288 B, interrupt 4,856
of 5,888 B, CPU1 1,924 of 2,560 B. No DSP, clock, voltage, flash map or project format change.

**Results.** The new scenarios pass on the parent's code too: plan 3 already landed the controls, so they pin behaviour
and fail only when it moves. `make test` 361 passed (360 + `recquant`), `make test-base` 126, `make check` clean, DSP
hashes 765 of 765.

**Outstanding hardware checks.** REC held with K3 on a unit while playing and stopped, a take off the grid at QUANT 0 and
100, and Feel's SEL row QUANT by ALGORITHM.

### Drum lengths

Plan 5 of the v0.35 sequencer ports is ported on branch
`loom-v035-seq`: `719f2208`, on parent `059916ad` (build `F5B1CCED`). In `main` since `de43915c`. No
device installation, publishing or migration.

**Source.** LOOM `v0.35` (`d1e649ee`), the feature hunked from `3aacb093` with the tag's sign fixes (`step_hit`'s and
`t_drum_len`'s `(int)LOCK_NONE`): `pattern.{c,h}` (`LANE_DLEN` 0xFFFB, `DLEN_MAX` 254, `drum_len`, `drum_len_plays`,
`lane_is_pool` taking the lane, `lane_pool_free` on `LANE_POOL` alone), `seq.{c,h}` (`nstep`, `drum_at`, `lock_step`,
`grid_go`, `kit_step`'s own drums, `kit_emit`'s skip, `fire_sub`, `fire_step`, `rec_key_on`), `app/dsp/synth.h`
`tp_dkey` (already here from plan 1), `ui.c`/`pages.c` (`drum_held`, `knob_drum_len`, `drum_len_put`,
`drum_len_turn`, `shown_own`/`shown_len`/`shown_pos`, `mv_len`, the title, grid and lights), `host.c`'s `expect dlen`,
`seq_test.c`'s `t_drum_len` and `drumlen.xy`. LOOM's `app/render.c` and `export_midi.xy` belong to its file exporter,
which RESON-8 has none of (see "Other deferrals").

**Adaptations.**
- **One byte a sound, as the tag:** the lane's `val[k]` for sound k + 1, 1..254; 255 (`LOCK_NONE`, an absent lane too)
  is PAT, which follows the whole pattern up to 256 steps. Neither 255 nor 256 is a fixed length. **The tag's dead knob
  is fixed in `drum_len_turn` alone:** leaving PAT starts from `min(PAT LEN + 1, 255)`, so at PAT LEN 255 and 256 the
  first click down is 254 (the tag stepped to 255 or 256, which `drum_len_put` turned back into PAT). `drumlen_ends.xy`
  makes each length the way a user does (K2 by one to 64 then by 16, a step tapped past the end for 254, 255 and 256)
  and checks 1, 16, 254, 254, 254 down and PAT up, the knob's text, the reader (`said DRM LEN 1`), a save and a load.
- **The lookups, and what they cost:** the tag's `drum_at` walks the track's lanes for every drum and every lock lane.
  Here `dlen_lane` finds the pattern's lane once (a walk of the track's own lanes through `lane_mask`), `drum_pos`
  reads a drum's byte (and takes its step modulo its length), `drum_own` reads all eleven. Per kit step:
  `pos_next`'s one `loop_after`; `dlen_lane` in `kit_step`, in `apply_locks` (with a `drum_pos` per lock lane) and in
  `fire_sub` once a ratchet; and for each sound with a length of its own whose own step has its hit, a `step_hit`
  scan of all `NLANE` (96) lanes and, through its `kit_emit`, a `step_tune` scan of all 96 and a `kit_lanes` walk --
  per ratchet again in `fire_sub`. A PAT-only kit pays the `dlen_lane` walks alone. **The worst case** is all eleven
  sounds on lengths of their own, each with its hit on its step: eleven times two 96-lane scans and a track-lanes walk
  a step (and a ratchet), the same order as today's worst case of eleven sounds each with hit settings of their own,
  not bounded below it. **Recording** adds, only while a take is on (`rec_dlen`: `seq.rec` and the record target's
  kit; final review I1), `rec_pass`'s `dlen_lane` and eleven `drum_pos` a step, and after a stall `skip_stale`'s walk
  of the own sounds over at most two of the longest own length that plays (at most 2 × 254 nsteps × 11 sounds); outside
  a take neither runs. No unit figure yet: the 320 MHz kit trial below is still to do.
- **`nstep` moves with every committed `next_pos`** (`pos_next`: one for the step after, else the distance a jump or a
  throw's loop goes), so both `skip_stale` paths count it: the walk through `pos_next`, the whole cycles at once by
  `w` times a cycle's count (its length, or 0 for a throw's loop that goes back to its start). Peeks (`next_peek`,
  `stale_at`) move nothing; the step `fire_step` reaches is counted once. A first step from a page counts from the
  pattern's loop start, as `tracks_go`'s `org_tick` does (the tag counts from step 1); `resync` and `loop_release`
  go through `grid_go` with the grid's count; `track_reset` (a scene's or a bar line's switch, a restart) clears it;
  a continue keeps it. While a track weaves (`wv_on`), every drum plays the woven step.
- **REPLACE by each drum's own playhead** (ours: the tag clears the whole step): `rec_pass` splits into the pattern's
  pass (`rec_step_pass`: the sounds that go with the pattern, unless the step's `rec_written` bit is set) and the
  own drums' (`rec_own_pass`: each one's hit at its own step, unless its `rec_dw` bit is set; one 2 × 11-word table for the
  record target). `rec_key_on` and `rec_count_in` set `rec_dw` for a drum of its own length and clear only the
  pattern's sounds on a step they replace. `skip_stale`'s bulk passes the own drums over the nsteps the skipped
  cycles cover (two of a sound's rounds clear it all, so at most two of the longest own length that plays, or two of a
  loop), then the pattern's as before. The own passes run only while a take is on (`rec_dlen`), and `seq_rec` clears
  `rec_dw` as a take begins, so no bit outlasts a take or carries to another kit (final review I1). A PAT-only kit and
  every synth track take the unchanged path.
- **Recording onto a drum's own step:** `rec_key_on` (the tag's: the look-ahead's step before, an early key's next)
  and, ours, `seq_rec_knob`: a key's motion (either bank, `tp_dkey`) lands on that drum's step from `seq_rec_pos`'s
  timing (`rec_pos`'s -1/0/+1), the kick's and the shared ones on the pattern's.
- **The pattern's metadata, not a step's:** `lane_is_pool` takes the lane, so step edits, moves, bar copies, clears
  and doubles, `step_has_lock`, `step_clear_locks`, `src_lane` and the dump's locks pass it. The random pool's clean-up
  (`lane_pool_free`) and our `xl_lane` (a sound or a player taking a track) name `LANE_POOL` alone, so a kit preset
  or a player change keeps the lengths. `act_clear_notes` (CLEAR notes) empties them with the steps, as the tag's;
  CLEAR locks leaves them; COPY PATTERN/PASTE and COPY TO EMPTY carry them as a lane.
- **The store (rule [54](../reson8/54-store-rules.md)):** the lane is one of PATT's `NLANE` lanes, so PATT's length,
  `PROJ_FORMAT` and the magic `R8BK` are unchanged and nothing converts: a project saved before has no such lane and
  every sound plays PAT (the frozen stores' dumps read as before). `patterns_clamp` keeps the lane (`lane_is_note`)
  and clamps it: a byte 0 or past `DLEN_MAX` is PAT, a byte past the eleven sounds is cleared, and the lane goes when
  nothing is left in it, when it is not T1-T8's, past its first page, or a second one on the same pattern. **A build
  before this one drops the lane** when it opens such a project (`patterns_clamp`: a parameter past `NTP` that is no
  note lane), so its sounds play the pattern's length there; the rest of the project loads.
- **The undo:** a length is a lane, so `undo_keep` stages it with the pattern's lanes; on a pattern with more than
  `UNDO_LANES` (25) lanes the stage holds none of them, and an undo leaves the lengths as it leaves the locks
  (`drumlen_edits.xy` checks both sides of the boundary). A step tapped past a drum's length makes it longer
  (`step_toggle`), one undo with the note. Every lane in use: `NO LANE LEFT`, the sound stays PAT.
- **The UI:** the light reads a snapshot of the shown track's `nstep` taken with the playheads (`drawn_take`), so it is
  the sequencer's count, up to the look-ahead's block ahead of `eng_step` (the tag reads `seq.t[].nstep` directly).
  The redraw hash takes `shown_len`. A held step's move and Feel's ROTATE go round the sound's own length (`mv_len`
  through `snd_len`), and ROTATE's count is kept within it (`rot_fold`); SEL's ROTATE turns the whole kit round the
  pattern's length.
- **Dump:** a `P<n> dlen d<k> <len>` line a pattern, apart from the random pool's `pool` line.
- **Audits:** `lane_loops_test.py` (`drum_len`, through `lane_val`), `lane_steps_test.py` (`drum_pos`'s `val[i]`, a
  sound's byte; `patterns_clamp` 12). Every `lane_is_pool`/`lane_is_note`/`lane_on` reader in `app/` was read for
  the new lane: each passes it through the pool rule or a parameter range.

**Tests.** `seq_test.c`: `t_drum_len` (the plan's acceptance: hats on 1, 13, 25, 37, kicks on 1, 17, 33, both on 49, with
their MIDI notes 36 and 38; the tag's blocks; PAT LEN 256 with a 254 hat wrapping while a PAT kick plays 255 and 256; a
jump; WEAVE the same with and without a length; recording onto the hat's step 5 at elapsed 17 with its motion in both
banks, the kick's and a shared lock on step 1, played back; under the look-ahead, a hat and its motion on its step
before, the kick's on the pattern's; an early hat across its wrap heard once; REPLACE and
overdub as the plan sets them), `t_step_stale` (g: the late step and 32 grid steps after it against uninterrupted
playback, the walk on a 16-step kit and three cycles at once on a 4-step one), `t_step_stale_replace` (a full skipped
cycle of the hat and a partial one, each sound by its own playhead), `t_step_stale_tempo` (the late step, the next
wrap, the hat three steps on). Scenarios: `drumlen.xy` (the tag's, undo as `HOME + OCT-`), `drumlen_ends.xy`,
`drumlen_edits.xy` (undo and redo, the light on the hat's step, MIDI note 38 recorded onto its step 5 with its pan by its mapped CC
(82) and its Engine KNOB 1 turned there, the kick's CC on step 1, COPY
PATTERN/PASTE, CLEAR locks and notes, every lane in use, the 25-lane boundary), `drumlen_store.xy` (malformed lanes
clamped over a save and a load), `drumlen_move.xy` (plans 2 and 3 with a 12-step hat over a 16-step kick: the move and
Feel's ROTATE wrap at 12, the count within 12, SEL's ROTATE at 16, the hat's steps past its end not lit). The
no-override event stream: a dense project (two kits with hit settings, chances, nudges, locks and ramps, two synths,
REPLACE recording with knob motion, a stale tempo, a throw's loop) gives the same 3,485 sink calls and the same
recorded patterns on the parent's sequencer and this one.

**Build.** Build `9A6A7B0F`, image **606,440 B** of the 630,716 B slot (**24,276 B free**; +3,664 B on `F5B1CCED`'s
602,776 B), RAM code 39,456 B (unchanged), `.data+.bss` 111,412 B (+136: `nstep`, `rec_dw`, the light's snapshot),
free SRAM 5,064 B. Main stack 8,052 of 12,288 B (unchanged), interrupt 4,884 of 5,888 B (+28, the tool's preferred
allocation 6,105 B; it was below that at the parent too), CPU1 1,924 of 2,560 B. No DSP, clock, voltage, flash map or
project format change.

**Results.** `make test` 366 passed (361 + the five scenarios), `make test-base` 126, `make check` clean, DSP hashes 765 of
765. RED on the parent: the seq tests against `059916ad`'s sequencer (the lane defined, nothing reading it) fail at
`t_drum_len`'s first hat (0 16 32 48), `t_step_stale` (g), `t_step_stale_replace`'s kit and `t_step_stale_tempo`'s
kit; the scenarios on the parent's `ui.c`/`pages.c` fail 16, 19, 19 and 19 lines (`drumlen`, `_ends`, `_edits`,
`_move`), `drumlen_move` 18 with only `mv_len`/`rot_fold`/the count back at the pattern's length, `drumlen_ends` 6
with the tag's `drum_len_turn`, and `drumlen_store` 2 without the clamp.

**Outstanding hardware checks (ruling R2: no device task).** The plan's 320 MHz trial on one unit at the two-block ring,
parent against candidate: the same demos and owner songs, a PAT-only kit, then all 11 drums at unequal lengths with dense
locks, ratchets, MIDI and recording; build IDs, workload, duration, the log's `aud all` means and worst, guards and
underruns, clean playback and no guard trip. If the scans cost, a per-track lookup from the lane masks, measured.
Then the controls by hand: DRM LEN on Steps and Feel, the light, recording a hat from the keys and from MIDI.

### Final review fixes

The final whole-branch review of `loom-v035-seq` (`8876f2bc..d45c0bbe`) found one critical, one important and three
minor items; the fixes are on the branch's tip, build `D9D8F02A`.

- **C1, a stage outliving a write it did not make.** A ROTATE click during a take opened a `U_PAT` stage that stayed
  open after the take; the next click went on with it (`rot_now`: `seq.rec` was 0 by then) and `mv_restore` rebuilt the
  whole pattern from the image taken before the recorded notes, which then neither played nor came back on undo.
  `mv_written` (`app/ui.c`): a take's write (`seq.note_dirty`, seen by the frame and at each click or OCT) ends any
  open move/rotate preview (`mv_stop`: the stage stays open and holds the write), so the next click or OCT starts from
  the pattern as it is, the history's grouping as after any other edit. A move or a paste preview has the same hole in
  principle, and the same check covers it; it is not reachable by hand (during a take the white keys play, and
  `rec_begin`'s `steps_let_go` ends a gesture), so its test is the rotate's. `rotate_end.xy`: a click in a take, a note
  recorded, the take stopped, a click: the note survives and moves, and undo takes the second click back alone.
- **C1's residual, a lock that changes nothing.** A take's lock written at the value its parameter already had (a CC
  repeating it, a knob against its end stop) sets no `note_dirty` and runs no `undo_run` (`set_tp` returns early), so a
  click's stage still outlived the take and the next click erased the lock. `rec_end` now ends any move/rotate preview
  open at the take's end (`mv_stop`), whatever wrote under it; inside the take `rot_now` already continues none.
  `rotate_end.xy`: a click in a take, the pan's CC repeated, the take stopped, a click: the lock moves with the note and
  undo keeps it. Build `FCBC49F1`: image 607,016 B (+12, **23,700 B free**), SRAM and stacks unchanged.
- **I1, the interrupt's work for a take outside one.** `rec_dlen` gates `rec_pass`'s own-length passes and
  `skip_stale`'s walk on `seq.rec`; the walk stops at two of the longest own length that plays (it was `2 × DLEN_MAX`,
  508, whatever played); `seq_rec` clears `rec_dw` at a take's start. Inside a take the result is the same: the
  passes' only effect outside one was clearing `rec_dw` bits nothing read, and two rounds of every own sound leave its
  bits and hits as any longer walk would. `t_drum_len_rec_idle` (`seq_test.c`): with all of the hat's bits set and no
  take, playing, a stall's walk and forty steps leave them set and the hits kept; `seq_rec` clears them.
  `t_step_stale*` and `t_drum_len` pass unchanged; the cost is stated under "Drum lengths" above.
- **m1, a refused move or ROTATE dropped a pending redo.** A stage's opening (`uh_open`) drops what was undone, and
  `uh_abort` cannot bring it back. With a redo pending, `mv_trial` first tries the click against the pattern's image
  (`proj_stage`) and its lanes' (on the stack), which `pat_stage` reads in place of the open stage, and takes it back
  as a refused preview is (`mv_reset`); refused there, nothing opens and the history is as it was. Without a redo
  pending nothing changes. `rotate_cap.xy` (K3 and SEL's ROTATE) and `stepmove_cap.xy` (the first OCT): a full pool,
  a redo pending, the refusal, then the redo.
- **m2, the hit room asked for nothing.** `cap_verdict` asks `hits_room` (a walk of every hit lane and undo stage) only
  when the plan has a fresh hit record; with none, `0 > room` could never refuse, so the verdict is the same.
- **m3, stale figures:** the plan's header and budget, the to-do's plan 1, 2 and 5 rows, and the cost paragraph above.

Build `D9D8F02A`: image 607,004 B of the 630,716 B slot (**23,712 B free**; +564 B on plan 5's `9A6A7B0F`), RAM code
39,456 B (unchanged), `.data+.bss` 111,420 B (+8: `mv_img`, `mv_img_l`), free SRAM 5,056 B; main stack 8,140 of
12,288 B (+88), interrupt 4,884 of 5,888 B (unchanged), CPU1 1,924 of 2,560 B. `make test` 366 passed, `make
test-base` 126, `make check` clean, DSP hashes 765 of 765. No unit run: the interrupt's saving outside a take is
argued from the code, not measured.

### Other deferrals and skips

- **`3aacb093` MIDI file export changes** apply to LOOM's `app/render.c` and `export_midi.xy`.
  RESON-8 has no file exporter (see `7feccf0` and `fa088b9` above). Revisit if that exporter is added.
- **`3aacb093` timestamped USB/TRS input.** The upstream queue schedules events a block later on a 32-frame
  grid and can split a render into eight stretches. Revisit with a device comparison of jitter, latency and
  underruns under dense MIDI on our two-block ring. Preserve the current render schedule meanwhile.
- **`3aacb093`, `36f5f59e`, `d1e649ee` sample audition and its tests, `96e8b766` missing-sounds URL,
  `ecc6bb3b` SD layout and `3a83d535` streaming docs.** No sample browser or SD build here. Our project
  audition is a different feature and our resources ship in the package. Revisit with a sample browser or
  separate resource installer. Any map change still requires its own review.
- **`3aacb093` debug page removal, tighter pool reserve and extra size flags on hot functions.** The build fits
  with diagnostics, current reserve and existing per-block optimizations. Revisit if space runs short with a
  device load comparison. **`36f5f59e` hub screenshot** belongs to LOOM's listing. Revisit for a RESON-8 listing.

### Local divergence from `8965f3a1`: the SEL list's exits

**A completed row goes up one list, and a refusal keeps its row (2026-12-14, a local change to `app/ui.c`, `app/pages.c`,
`app/bt.c`, `app/host.c` and the host scenarios):** with `8965f3a1` ported, SEL still closed the whole tree —
`action_run` ended in one `list_end()`, `ask_end(1)` closed before the operation it asked about, and the saves
closed their own lists — so a chosen Bluetooth device, a refused paste or a failed write dropped the player back to
Arrange. The design governs, and the behaviour is the
divergence, not the port: HOME backs up one list; SEL opens a child, or completes the row and goes up one; the row's
own operation says what happened (`act_res`, `action_run`'s `AR_STAY`/`AR_DONE`/`AR_ASK`) and the caller decides the
exit (`list_done`), with the initiating action carried through a question in `pend_act`/`pend_list`.
Only LOAD PROJECT, SAVE TO and NEW PROJECT close every level, keeping the page they were opened from (Arrange stays
Arrange, Song stays Song, a GLO page stays its own); a track page the loaded project has not falls back as a track
change does (`page_after_load`: the button's first page, and the MOD track's Lanes page its way back). A refusal, a
failed save, STOP FIRST and a full MOD lane pool stay on their row;
`save_project`'s result reaches the caller, so a failed SAVE TO still leaves that project open. The device lists
return to BLUETOOTH on the row they were opened from (`bt_row` reports the radio's and the device's answer), a
restarted scan keeps LOOK AGAIN picked (`lst.hold`, `list_refind` in `app/pages.c`, the parent stand-in's promotion
in `app/bt.c`), and the parent row names the device the platform reconnected. A cancelled question finds its row
again by kind as well as id (the action, then a pick, so FORGET keeps its device after a scan moved the rows under
the question), and PRESETS turned while a question is up no longer runs the row beneath it. BT MIDI and the slot-x
settings are settings again — ALGORITHM sets, SEL goes back (`pick_sets`) — and the MOD lane hint is matched on
the row's kind as well as its id. AUDIO TO's hint was the separate `430b7c81`.

Verified on the host: `tests/scenarios/sel_exits.xy` (new: the setting and knob exits, the MOD lane's row, both
answers to every question, empty and replaced preset and kit slots, the three project rows from Arrange, Song and
GLO, STOP FIRST, PLAY SONG on an empty song, a partial paste against a refusal), `bluetooth.xy` (rewritten: the
walks, the connect and FORGET landings, LOOK AGAIN, the four HOME taps), and the retained rows in `condpaste.xy`,
`barroom.xy`, `kitcopy.xy`, `throwcopy.xy`, `edits.xy` and `modtrack.xy`, with `kits.xy`, `projects.xy` and
`audioto_setup.xy`.
`tools/lint_sel_exits.py` is in `tools/lint.py`'s `LINTS` and fails a `list_end()` inside the row dispatch, the
confirmation or a save helper, with `/* sel-exits: own -- why */` the local exception: it flags `HEAD`'s `app/ui.c`
(`ask_end`, `act_save_kit` and `action_run`'s two) and passes the shipped one. The audio list's `LOOKING` line reads
"for devices" where it said "for headphones or speakers": the `LOOK AGAIN` scenario is the first to have the
host speak it, and the old line was wider than the header. `make test` 347, `make check` clean, and the native
build 594,436 B (+408 on 594,028) with free SRAM 5,200 B (5,216 before). `docs/MANUAL.md`'s "The SEL list" and
"Bluetooth". No store, flash map, DSP, clock or supply change, and no upstream marker moves: this is the tree's own
behaviour on top of the port, so the LOOM markers above stand as they are.

### Verification

Against `cbcf2084` (`D2B3BA05`), `make build` produced `2ADBDD39`, **597,356 → 594,208 B** (−3,148 B),
**3,740 B free** of 597,948. RAM code 39,456 B, `.data+.bss` 111,260 B and free SRAM 5,216 B are unchanged.
Both builds report the same interrupt stack estimate of 4,856 B within 5,888 B, below the tool's preferred
6,070 B allocation. No DSP, CPU clock, voltage, flash map or project format change. No device installation or
hardware performance measurement.

`make test` passed 346 tests, including the latch scenarios and layout sweep. All 765 DSP hashes matched.
The optional web emulator was skipped. `make test-base` passed 126 tests. `make check` passed.

## Round 2026-12-16 — LOOM's v0.36 and v0.37; fm1-base's Bluetooth fixes

Reviewed LOOM `3a83d535..800b5ee7` (90 commits), fm1-base `a62027d..72e48cb` (7) and felucca-bsp at `135fe4b` (none
new), on `sync-2026-12-16` from `70bcba17`. What the round leaves, in order, with the owner's decisions of the day, is
[81](../reson8/81-loom-v037-programme.md). Store changes need no version bump and no converter (no
backward compatibility while private; a benchmark or bisect on an older build loads that build's own songs).

### Taken (this round's branch)

| Source | What | Here |
|---|---|---|
| LOOM `745e11ad` | Hold an empty step, tap a later one: a note is added, that long | fix; `step_length_to` set a length on an empty step and added no note |
| LOOM `43758e41` | A held step's tricks have one page; a lock editor counts its module's pages | fix, adapted: `edpg`/`ED_TRICK` for upstream's `lockpg`/`trickpg` |
| LOOM `44dbf976` (its card parts) | A card's line ending in a comma read as a stop; large type's pill | fix |
| LOOM `9e6f6cf2` | PAT LEN turned just after a step | the test only: our `resync` already keeps the place (upstream's `t_len_live` passes on our `seq.c`) |
| LOOM `7b24e1ea`, `bc00cffb`, `82acc4bf` | GLO held: Mix's keys from any page; silent; a part-muted kit's key flashes | the pages are upstream's |
| LOOM `12fb38fb` (its lights) | A kit's black keys glow and flash; COND's page 2 named Routing | reads our `eng_drum_hit_ms`; its drumline half is landing 2 of 81, its `presets_image` hunk n/a (no such image) |
| LOOM `ae4cd58f`, `0933152b` | Weave as ARP's second page; the LFO's second page only while on; the shared LFO's lights | the pages are upstream's |
| LOOM `dce199b6`, `638bad8c` (pages) | MOD's list names a track's engine and sound | `val` 24 → 28 as upstream (+160 B SRAM) |
| LOOM `c354626b` | CLEAR HAT (a kit's sound off every step) | adapted to drum lengths and the undo stage's room |
| LOOM `82d9ada1` | Strum's chord knob (held, scale shapes, fixed shapes) | control rate, on `TP_P3` |
| LOOM `1f20d84c`, `26f8c332`, `ae2ec764` | The shared LFO's pump; the pumps' pictures and record | control rate, close to upstream's code; +208 B SRAM |
| LOOM `bf25705c` (control half) | The throws' sines and `glfo_kits` skipped while unused | bit-identical |
| LOOM `a7b7b4c8`, `d3e4c81a` | The lush reverb's ring places once while still; its values scaled once a tick | rebuilt in `lush_ticks`' still path (our ring is masked, not compare-wrapped); exact; a unit figure |
| ~~LOOM `0cc5b9dc`~~ | USB recording: core 2's tracks added only where it played, one run a track | **ported, measured, reverted** (`8fccf519`): exact on the ten channels, but on unit 1 synth0 with USB audio taken rose 0.93 over without, against 0.55 on `main`. Revisit with a design that keeps the add off core 1's path after the wait |
| LOOM `7c312d88` (the tilt) | The tilt among the colours in the list's order | ids unchanged |
| LOOM `3609a235` + fm1-base `72e48cb` | MIDI Song Position Pointer over USB and TRS; Start from the song's first slot | adapted: `song_pos` set through the sequencer, not from the main loop (`seq.h`'s contract) |
| LOOM `9599d5d2`, `50add230`, `cfa9f7a5` | Help text and the manual's MIDI section | the strings we have; no SD part; its Euclid strings: landing 5 ([86](../reson8/86-euclid.md)) |
| fm1-base `21a823b` | Bluetooth audio follows the headphones' packet limit | fix; same stack, the pre-images identical |
| fm1-base `a274e2c` | The installer's classic install on Linux and ChromeOS | fix |
| fm1-base `4636d03`, `92040b6` | `FM1B_BT_STATS` and `bt_stats.py`; the pacing buffer | vendored, off; our `FM1B_BT_LOG` reboot moves off `bta 11` so upstream's numbers hold |

### Taken as landings of their own ([81](../reson8/81-loom-v037-programme.md))

The plate's tail (`2e963287`, `2d9b824a`; landed 2026-12-16, [82](../reson8/82-plate-tail.md)); the drum filter envelope (`3e210782`, `12fb38fb`'s drumline half; landed 2026-12-16,
[83](../reson8/83-drum-filter-envelope.md)); the
time signature (`a552ed2e`; landed 2026-12-17 on `loom-meter`, not yet merged, [84](../reson8/84-time-signature.md));
"-", no pattern (`c69dfbf0`, `2a46ab6c`, `d1f1981d`, `571b4a3e`, `44dbf976`'s reader part, `5f072357`; landed
2026-12-17 on `loom-meter`, not yet merged, [85](../reson8/85-no-pattern.md)); Euclid (`024298d7`, `5ecfceaa`, `a675e8a1`); the gate (`d3c06339`, `1f4220d1`, `7c312d88`'s gate,
`1158c677`, `d1550a29`) and the phaser's jet and deep (`4734f38f`, `2d9b824a`'s jet, `11ef00c0`; landed: `ad1c3590`,
[88](../reson8/88-gate-and-jet.md)); Bluetooth at its
true rate (fm1-base `fe97483`; taken; landed: `f98ae8b8`, on the chip's converter, with copex,
[89](../reson8/89-bt-true-rate.md)). Trials on the unit: `af0209be`, `f92d5b37`, `94af3196`'s
`key_post`.

**SPP's origin (round R's `3609a235` port), noted at landing 3.** A Song Position Pointer into a bar starts the bar count
at the start: `do_start` turns the pointer into a slot, bars and `rest` sixteenths, but starts `step_tick` and `in_bar` at
0, so the next bar line comes a whole bar after the start, not after the sixteenths left in the DAW's bar. Upstream's and
round R's, in 4/4 too. The time signature's landing takes SPP's bar from `bar_now` and pins the origin (`t_meter_ahead`
(i)); the fix (`step_tick`, `in_bar` and `bar_six` from the pointer) is its own change, a row on
[the to-do list](../reson8/TODO.md).

### Not taken, with the reason

- **Here another way:** `11f39f7c` (the master's last stretch on core 2: `engine.c`'s `mst_finish` after the
  look-ahead), `ab0d65a0` (the RAT's mono path, landing 4), `19b85327` (admission: our ring's own `LOAD_ADMIT_RING` and
  `GUARD_OFF_RING`, measured here; its silent-voice fix is `v_sounding`), `8a7abbca` (the sliced erase, on here since
  2026-12-09), `800b5ee7` (LLVM 23.1.7-4, `3cf40792`), `2bc2544c` (`lush_glide`'s own attribute).
- **Against a decision:** `7b2014e6` (the encoder as a render job: `bt_audio_jobs` is refused, `bt_handoff` encodes a
  block on a free core). Revisit only if `bt_handoff` goes.
- **Bluetooth's tuning:** `589d332c` (admit 80 while streaming), `eaa7b373` (12 packets, +105 ms), fm1-base `191b06d`
  (`bt_catch`, inert under `FM1B_AUDIO_RING`). Our admission and ring were measured with Bluetooth on. Revisit when a
  Bluetooth run shows `ring … under` above 0 or gaps are heard.
- **n/a:** upstream's engines (`e68f2f59`/`246268f8`, `638bad8c`'s `trk_light`, `9d910605`), the sampler (`45af07c3`),
  the SD build (`2b524695`, `56d8c3e4`, `55d862b2`), a RAM `synth_note_on` (`f125ac80`, `f575bbff`, `48a5c302`),
  `PRESET_TPL` (`8b4f3d37`), `plat_bta_job` (`8986fc3a`: no caller
  while `bt_audio_jobs` is refused), `1f4220d1`'s test overrun and the delay's rare code (no such tests or smear here).
- **The delay's split loop** (`bf25705c`'s DSP half): `do_delay` has no wobble or smear and already its fast path;
  two branches a sample remain. Revisit if a delay-heavy unit figure points at them.
- **Size, parked while the slot has room** (~23.7 KB): `4b22f80b`, `adc13b32`, `084f6c7e`, `59bfb7cb`, `779eb444`,
  `01134fce`, `3811feec`, `89e0e8e6`, and PR #82 (`76f835c7`: `c5c2a3b2`, `94af3196`, `54cb5157`, `d52f5e35`,
  `52db72d2`, `9615860d`, `1af89ec1`, `a67b418a`). Revisit when the slot is short ([81](../reson8/81-loom-v037-programme.md),
  "Parked").

The "On watch" sliced erase below is retired: it is on here, and upstream's standard build ships it (`8a7abbca`).

## Round 2026-12-18 — LOOM's kit audition, player locks, play direction, free play; the flash gate's CPU1 bit

Reviewed LOOM `800b5ee7..9f5b9e36` (34 commits), fm1-base `72e48cb..aa90426` (7; `70a04ea` already here) and
felucca-bsp `135fe4b..e825882` (4), on `sync-2026-12-18` from `50206a0d`. Ported on three branches: `r1218-app` (the sequencer and the pages), `r1218-engine` (the MIDI tracks' LFO, the
sends' memory, the PSX order, the platform) and `r1218-fixes` (CC 19, the LFO's random shape). What it leaves is
[90](../reson8/90-loom-v038-programme.md).

### Taken

| Source | What | Kind |
|---|---|---|
| LOOM `ca220e02` | A kit's FIRST NOTE: its sounds' MIDI notes in and out start there | capability, control rate |
| LOOM `3f5a8341`, `28bb5531`, `bdcda0ba` | KIT's audition (turning the row loads the kit, heard on the pattern) and its custom entry (an edited kit first; custom when the kit is none of the stored ones) | quality-of-life |
| LOOM `550b005e`, `48d8e69c`, `702a3979` | Solo is HOME + a black key on Mix, not a held key (a hold was too easy by accident) | ergonomics, a fix |
| LOOM `60b44919`, `f062895f`, `dd7fd3b9`, `0df6fc9b` | The player as a lock, every player setting lockable; a held step's ARP pages as one set | capability, control rate |
| LOOM `a543ed69`, `130a966c` | MOD lanes: PAGE rows name what a page holds; the Players pages as lane targets | pages |
| LOOM `9d5adead`, `4acea1c1`, `cac0c5be` | A pattern's play direction (forward, reverse, ping-pong, random), Steps' KNOB 4, from the track's count of steps | capability, control rate; checked against the look-ahead |
| LOOM `5f622c09` | A trick's own chance (percentages, A:B, FILL, LAST, NOT FILL) | capability, control rate |
| LOOM `45e16aed` | Free play: SEQ tapped on Steps, the keys play the track (its `base` bump is fm1-base's row below) | quality-of-life |
| LOOM `327d6f3c` | An arp's note no longer hangs when its key is let go at a step | fix |
| LOOM `a42de899` | Loop throws come back in step on an external MIDI clock | fix |
| LOOM `544a52dc` | A project opened after another gets its sends' memory as at a fresh start | its case as a guard only: here a load gives every pool run back (`efx_pool_reset`), so the defect has no path; its card test n/a |
| LOOM `f8bdcca4` | MIDI tracks have an LFO, and the shared LFO moves them (CCs and bend, every 256 frames, only what moved) | capability, control rate |
| LOOM `1b7661f0` (the PSX half) | The PSX reverbs' tick in its order | fix; moves the PSX reverbs' `dsp_hash` cases |
| LOOM `b609d235`, `3bf8793a`, `51c6864e`, `10c1aaca` | The manual's lines and help text for what is here | docs |
| LOOM `a05aebd3` (its LFO half) | The LFO's random shape (a fresh value a cycle, held) | misfiled n/a among LOOM-8's engines in round 2026-11-27; taken |
| LOOM `CC_FX`'s CC 19 | CC 19 on FX I / FX II is the return (ours drove the fourth knob; our manual already said the return) | fix, found by the round's audit |
| fm1-base `aa90426` | Bluetooth MIDI clock: a late tick no longer holds the clock back, no tick dropped | fix |
| fm1-base `d5f4cb5` = felucca-bsp `e522f0f` | The flash gate sees a running CPU1 (`C1_CON` bit 1, not bit 3) | fix: the windows that wait for the second core's job (`6b17864`) read the wrong bit |
| fm1-base `7a8b5e5` = felucca-bsp `3c723e7`, `e825882` | The USB host: SET_ADDRESS again after a reset; a root device asked once frames go out (an OXI ONE) | fix |
| fm1-base `c238df3` | SD: the start before the panel takes the card to ready | vendored, inert (no `FM1B_SD`) |

### Not taken, with the reason

- **Here another way:** `637888e1`/`95c1f904` (UPKR for the boot records: fm1-base `70a04ea`, `02356478`),
  `b737e323` (pi32v2 LLVM 23.1.8-1: `351fb9ac`), `22ad4683` and `45e16aed`'s `base` bumps (fm1-base's rows above).
- **The delay's and reverbs' half-band** (`1b7661f0`'s other half: lush, shimmer and lush S through HB15, the delay in
  through HB15 and back through a 10 kHz two-pole): audio path, dearer by upstream's host count (delay 118 → 173 a
  sample, lush S 293 → 354) and 448 B of SRAM for the two sends. Here the delay and lush only (no shimmer or lush S).
  The owner wants a blind listening round to justify the cost (2026-12-18): built on `r1218-hb15` in our
  `fx.c`/`efx.c`; the round waits for lush S and shimmer (below) and covers them too, then a unit figure if it is kept.
- **Found missing this round** (wanted): lush S (`1fb8d33`) and its place as the default reverb with
  the TYPE row's order (`e1bbf4e`, `53e6af0`), shimmer (`feebbd1`) and the delay's WOBBLE and SMEAR (`eb136ead`). Round
  2026-11-29 sent lush S to landing 4, whose spec left it and the rest "not in this band" with no row; round 2026-11-27
  filed shimmer n/a among LOOM-8's engines, though it is a reverb mode. A landing of their own on `reverb-modes`.
- **The track LFO on every insert knob** (`cb4b5740`, `893e17b6`): upstream's knobs already took the LFO's offset a
  block; here Insert 2's are read without it and Insert 1 has two knobs, so the reach adds per-block work. With the
  Insert 1 landing ([90](../reson8/90-loom-v038-programme.md) 3), measured there.
- **The rest of the deferral audit** (2026-12-18): Insert 1 holding any effect and its ring-out (`543e088`), 64 user
  presets and packs (`b471084` and its tools), PROJECTS' per-slot rows (`481c9e7`, `4a71af8`, `2ea25a2`), a kit's sends
  through its dynamic filter (`fdfddc0`, `7c5bb50`): wanted, landings of [90](../reson8/90-loom-v038-programme.md);
  `9d910605`'s shared filter to the parked size work; `12f3c78` (exact silence, KOI here now) and `0cc5b9dc`'s design
  on [the to-do](../reson8/TODO.md).
- **The manual's rewrite** (`9f5b9e36`): LOOM-8's manual reordered with worked examples; ours is RESON-8's own text and
  takes each feature's lines with its port. Revisit when the owner wants our manual restructured.

## Round 2026-12-19: Strum's conductor chord, COND's chord name, a scene key over the song; the Bluetooth log's bound

Reviewed LOOM `9f5b9e36..81f24644` (8 commits), fm1-base `aa90426..0dfcbf5` (6) and felucca-bsp `e825882..033f827`
(3), on `sync-2026-12-19` from `d0e34c69`.

### Taken

| Source | What | Kind |
|---|---|---|
| LOOM `f0d4e8d7` | A scene's key while the song plays: the scene comes at the bar line and the song stops following its slots (`cue_over_song`, read by `bar_next`, so `line_plan`'s look-ahead sees the cue too) | fix; `songcue.xy` fails on the code before |
| LOOM `f0d4e8d7` | RANDOMIZE KIT changes all eleven sounds, each keeping its model | fix; `kitrandom.xy` |
| LOOM `f0d4e8d7` | MOD lane shapes said as the page names them (RAMP, SLOW START, SLOW END) | words |
| LOOM `f0d4e8d7` | PRESETS does nothing in a SEL list; SEL runs a row (our `ui.ask` guard kept). It reverses `sel_exits.xy`'s "PRESETS turned on a row runs it", which the 2026-12-14 design had kept only because upstream did it then | fix |
| LOOM `f0d4e8d7` | The pump's conductor source reads "cond" (it was cut to "conducto"); `words.tsv`; `fits.xy` cut to the pump | words |
| LOOM `f0d4e8d7`, `2991ed97` | `lockenv.xy` as a guard (a hybrid's five ENV pages from a held step), with the host's `expect lockpage`: our lock editor already steps every group by `grp_page` | already right here |
| LOOM `571e292b` | Strum's KNOB 4 `cond`: the conductor's chord, each note at or above the key, the triad with no chord yet; a one-note strum step plays KNOB 4's shape (`CH_COND`, last so saved shapes keep their values) | capability, control rate; `strumcond.xy` |
| LOOM `81f24644` | COND's headline names the chord ("Am7", "in C major"); KNOB 3 "keys to" is "hear", shown as "heard on T3". Upstream's large-type layout not taken; our `brain_large` takes the new string | pages; `condhead.xy` |
| fm1-base `e635cda` | The Bluetooth diagnostic line stops at its buffer's end (`put_dec_n`, `put_c`; it ran 3 bytes past after ~30,000 packets, onto `ble_poll`'s saved r4) | fix; applied as written, `base/tests/bt/run.sh` 43/43 |

Checked and not needed here: a mod envelope's TARGET kept while idle (our `menv_target_ok` refuses an idle knob, so "-"
is by design), acid's "out low cut" and tartan's "cond" (no acid, no tartan), the delay-cap message (no `dl_cap_say`),
THREE PROJECTS (eight slots here), "floor" (already ours), the samples pages and `firmware.json`.

**Verification.** `make test` 435 → 437 (`songcue`, `kitrandom`, `lockenv`, `fits`, `strumcond`, `condhead`), `make
check` clean, `dsp_hash` 1,067 / 0 differ after each commit. Image 621,264 → 621,636 B (+372), free SRAM 12,560 B and
stacks unchanged. No unit run: nothing in it moves audio or the store.

### A landing of its own

- **The delay at half rate throughout** (LOOM `d9c9ca4b`, issue 96): audio path, and our delay is landing 2 of 90's
  form with WOBBLE and SMEAR. It is rebuilt in our `efx.c`, re-based in `dsp_hash` and measured on the unit. It is the
  round's optimisation: upstream's host figure is 173 → 151 instructions a sample, and ours is 228 today. A row in
  [the to-do](../reson8/TODO.md).

### Not taken, with the reason

- **The card build's streamed reads**: fm1-base `58fe6af`, `348b736`, `0dfcbf5`; felucca-bsp `6029fd5`, `45d2a06`,
  `033f827` (`usb_sx_pump`, `usb_sx_stream`, `usb_sx_put`, `usb_sx_wait`); LOOM `b76fc731`. Card files (`0x77`) need
  `FM1B_SD` and `device/files.c`, which this tree has never had (round 2026-12-13 skipped `a62027d` for the same
  reason). Revisit when RESON-8 gets a card build, or when a bulk read over USB (the backup) wants the stream's
  ~550 KB/s.
- **LOOM-8 SD's export and backup pages**: LOOM `edc42a5d`, `75c03d6e` (`app/web/export`, `app/web/backup`, the card
  build's wasm, `APP_CARD_FILES_LEND`). This tree has no web export or backup page of its own and no card build.
- **fm1-base `b12a2ec`**: the backup page picks its sections by the identity of a firmware that has two builds (A|B),
  and `fm1_backup.py` learns LOOM-8 SD's magic. RESON-8 ships one build, and our page has diverged. Revisit if it ever
  ships two.

## Round 2026-12-19b: a Start waits for the clock's first tick; HOME resets a SEL row; PRESETS steps the kits; a held kit's keys flash

Reviewed LOOM `81f24644..f32732eb` (8 commits) and fm1-base `0dfcbf5..3a13209` (3); felucca-bsp had nothing past
`033f827`. On `sync-2026-12-19b` from `f75d666e`.

### Taken

| Source | What | Kind |
|---|---|---|
| LOOM `1f11f414` | A Start or Continue in with no clock running waits for the clock's first tick; half a second without one, the FM-1's own time. Here it was worse than upstream's: at 120 BPM steps 1-3 played at 0, 5,512 and 6,430 samples (wanted 918, 6,431, 11,943), step 3 doubling one tick after step 2, because the first tick re-seeded our stage-5 loop onto a sixteenth already played and snapped. Rebuilt in our shape: `seq_ext_start` asks (`req_ext`), `do_start` arms nothing while `ext_wait` holds (as REC's first-key wait), `ext_wait_end` starts the transport on the tick and `ext_ticks` seeds the loop there. `seq_ext_from` records the port on a Start too | fix; `seq_test` `ext-cold-start` (upstream's, plus the old port refused during the wait) fails on the code before; `spp.xy` |
| LOOM `45bf8798` | HOME + ALGORITHM on a SEL list row puts its value back to its default (`list_reset`, `list_change_do`). No knit here: its OSC 1 LEVEL and SWEEP TO rows left out; PLAY MODE is a kit's only | QoL; `listreset.xy` (ours, in place of `knitextras.xy`'s lines) fails four checks on the code before |
| LOOM `156ef246` | PRESETS on a kit's sound pages already stepped the kits here (our `5e9a2167`); taken: where the step starts when the track's name matches no kit (the kit its sounds are, `kit_stored`), and the kits counted once. No `kit_quiet`: our `kit_step` calls `kit_apply`, not `act_kit`, and `undo_run` already joins a run of turns into one undo step | QoL; `kitpresets.xy` fails on the code before ("KIT 1/11 Loom"); `kitpreset.xy` follows |
| LOOM `f32732eb` | A kit's black key held on Arrange or Mix: its sounds glow on the white keys and flash as they play, dark when muted (`eng_hit_trk`, `leds`) | QoL; `kitholdflash.xy` with four `expect keys` added (upstream's only printed the lights, and passed on the code before) |

### Already here

- **LOOM `701223f2`** (KIT's audition keeps the picked row when a kit adds a row above it): upstream's `kitaudition.xy`
  lines pass on our tree. Our kit list has no sample row above KIT; the row that comes is below it.
- **fm1-base `85fb705`** (the codec clocked before the screen and the app's start, no pop): ours since 2026-11-09,
  `audio_init` right after the flash check, and SAFE MODE never calls it, so upstream's ALNK0 mask in `safe_main` is
  not needed. LOOM `63a1bfc2` is its submodule bump.

### A landing of its own

- **LOOM `624c6806`, the MIDI clock in's phase-locked loop**: what it is for, steps that do not copy each tick's jitter,
  our one-clock stage 5 already does (`ext_steer`). Two parts are not here and are a row in
  [the to-do](../reson8/TODO.md): **SYNC** (Setup > MIDI, auto 75 ms early on a Bluetooth clock, or -20 to +150 ms; in
  `proj.rsv[9]`'s high four bits, free here), built on our loop; and **the look-ahead on a clock in** (`la_enable` is
  off while `seq.ext` is set), which needs a unit measurement. LOOM `2aab6bf4` is upstream's design for its loop; ours
  is the one-clock spec's §6.

### `624c6806`, landed on our loop after the round

On `clock-sync-lookahead`. **SYNC** (`d29e4624`): upstream's names (`SYNC_AT`, `SYNC_MS`, `eng_sync_q8`, `A_SYNC`,
`DEV_BITS9`), the offset aimed in `ext_steer` (`e = -at_tick(...) - sync_q8`), so a steady clock locks with the steps
offset and no snap; a change over a block snaps once. **The look-ahead on a clock in** (`23b93651`): `seq_ext_clock`
takes `s->ahead` as the tick's lead (`ext_lead`), `ext_steer` and `ext_wait_end` subtract it; without it every step
locked 256 samples late. **A Start with the clock running** (`424908f1`): `1f11f414`'s wait for every Start or
Continue under RECEIVE, the tempo kept; a tick before the Start in the same drain is the old beat's (`ext_pre`), one
after it the downbeat. Left: a Start while playing under the look-ahead whose tick shares its block plays step 1 a
block late, then steered back. Tests: `seq_test` `ext-sync`, `ext-sync-change`, `ext-lookahead`, `ext-start-running`
(47 cases, 36 failing before), `sync.xy`. Image 624,532 → 624,940 B, free SRAM 14,256 → 14,224 B, `dsp_hash` 0 differ.
Unit 1, long_exp under a 122 BPM clock in (`../../FM1-HISTORY.md` 2026-12-19): `aud all` 68.44 → 71.34, the rise in `pm`
voices the guard trimmed less (tails 244 → 186, worst block 150 → 140 %), `seq` −1.44; below the song on its own clock.
Upstream's own loop (`pll_*`) and its design `2aab6bf4` are not taken: ours is the one-clock spec's §6.

### Not taken, with the reason

- **fm1-base `13612d3`** (the backup test's counters `volatile` for gcc's `-Wclobbered`): the block it fixes came with
  `a214ed5`, not taken here (round 2026-12-12). Read again in round 2026-12-24, the second: still not taken.
- **fm1-base `3a13209`** (an OSV ignore for a glibc CVE in the build image): the container's supply-chain files are
  vendored and unused here (round 2026-11-24); this tree builds natively. Revisit if RESON-8 builds in that image.

**Verification.** `make test` 432 → 435 (`listreset`, `kitpresets`, `kitholdflash`; `ext-cold-start` is inside
`seq_test`), `make check` clean, `dsp_hash` 1,083 / 0 differ. Image 623,900 → 624,532 B (+632: the clock fix +240, the UI +388, layout +4);
free SRAM 14,256 B and the stacks unchanged (`main`'s build reads the same 5,252 B interrupt stack). No unit run:
nothing moves audio or the store. The clock fix's MIDI Start is a candidate for the next unit check with a DAW that
starts its clock with the transport.

## `70a04ea`, UPKR for the boot load images (2026-12-17)

**Source.** fm1-base `70a04ea` ("Offer UPKR for boot-packed RAM code and data", PR #130, merged `fd959f2`): an
optional `boot_pack = "upkr"` codec for `.ram_text` and `.data`, a bounded decoder (`device/boot_upkr.h`, 641 bytes of
scratch, CRC16 per section) and the packer's call to UPKR 0.2.3 (`-9 -p 2`, pinned cargo revision
`a9e56d9d50d1f64cab7590f2c584a12b173e7715`). Branch `upkr-boot`; **Ported to** for fm1-base gains `70a04ea`, above.

**Path mapping.** The same paths: `base/device/boot_upkr.h` (new), `base/device/main_fm1.c`, `base/tools/boot_pack.py`,
`base/tools/build.py`, `base/tests/boot_pack_test.c`, `base/tests/boot_pack_test.sh`, `base/tests/run_tests.sh` and
`base/CREDITS.md`. `app/fm1.toml` switches this product to `boot_pack = "upkr"` (upstream keeps `true` as the default).

**Adaptations.**

- `base/tools/build.py`'s local patches stay: the native LLVM toolchain path and the packed-SRAM layout. Upstream's
  decoder check moves before the SRAM branch (removing the two copies here); its message names the codec
  (`UPKR` or `LZMA`).
- `base/tests/run_tests.sh` keeps the `LIST=1`/`ONLY=` hooks the make rules use; only the `boot-pack` comment changes.
- `base/device/main_fm1.c`'s boot region has no local changes: the commit's hunks apply as upstream wrote them.
- The build needs `upkr` on `PATH` or `UPKR` set (0.2.3); upstream's CI installs the pinned revision. `base/tests/boot_pack_test.sh` runs both decoders when UPKR is available, so `make test-base`
  covers UPKR here.

**Verification.** Build `5EF882C9` against `C464BF90` (LZMA on 23.1.8-1): image 618,616 -> 617,900 B (-716), the
load images 40,504 B raw stored as 24,320 B by UPKR against 24,380 B by LZMA (-60), the rest the decoder's own code;
RAM code 39,664 B unchanged, free SRAM 11,872 B unchanged, main stack 8,276 -> 8,268 B, interrupt stack 4,900 B and
CPU1 1,992 B unchanged. The build's boot-decoder XIP closure check passes for `boot_upkr`. `boot_pack_test.sh` passes
both codecs; `make test` 400, `make test-base` 126, `make check` clean, `dsp_hash` 1,030 / 0 differ / 0 new. No unit
run.

**Not ported.** The other upstream commits after `72e48cb` (`c238df3`, `d5f4cb5`, `7a8b5e5`, `aa90426`): not part of
this change.

## Round 2026-12-21: REC's count-only click, HOME's fine pattern length, arp converge/diverge, knob lists and Steps length bars

Ranges read: LOOM `f32732eb..b95c8b64` (29 commits, six merges and 23 others), fm1-base `3a13209..290bd39` (1 commit),
felucca-bsp `033f827..origin/main` (empty: head unchanged). On `sync-2026-12-21` from `d56f36c2`.

### Taken (LOOM)

| Sha | What | Kind |
|---|---|---|
| `77035354`, `f8ad71b3` | REC > CLICK "count only": `SEQ_METRO_COUNT = 3`, knob order off, count only, rec only, on; picking it while COUNT is off raises COUNT to 1 bar and restores it if the same hold turns past it; no count-in click on the downbeat | sequencer + page/fix |
| `09bd914b` | Steps and MOD: hold HOME and turn KNOB 2 to change PAT LEN one step a click, even above 64 (raw detents, no bar snap); panel hints name KNOB 2 fine length | page/control |
| `34f77406` | A kit's black key held (Arrange, Mix, GLO held): one `kit_held_keys()`, its sounds on white keys 1-11 lit unless muted and dark a moment as each plays (#88); the held key names the kit whose hits flash off Mix too | UI fix |
| `8534f750` | Stop takes the conductor's chord back to the scene's stored degree, as PLAY does (#103) | sequencer fix |
| `6295e5c2` | The MOD track's LEARN stays armed when ALGORITHM picks another track; picking MOD clears it (#105) | UI fix |
| `eeaf2f3a`, `53cb8182` | Arp: converge and diverge patterns; hi pedal style (was top ped); words and manual; seq tests | sequencer + words |
| `fc92b568` | Progress bars on all active knobs, including categorical knobs; bar value clamped | page UI |
| `96b54500`, `e43785a1` | A list's knob shows where it is in its options (pills up to 5, a thumb along a thin track from 6); lists flagged; bar at its first option draws no empty amount bar | page UI |
| `cb0f427c` | Knob indicators 2 px (large type 1 px) up off the hints; list flags for the pattern pickers, weaves' FROM/PATTERN, SLOT/SCENE, MIDI channel and CCs, mod envelope target/control, GROUP/KEYS, and the other named picks | page UI |
| `2ea27c18`, `4909a5b3` | Steps: stacked overlapping length bars (up to six lanes), fractional quarter-step widths, wrap-around arrows; a held step's 1-step bar stays visible and draws solid white on top (#107) | page UI |
| `1bb93f07` | Arrange's breadcrumb names the track ALGORITHM picked and its engine (the scene when MOD is picked) (#108) | page UI |
| `5d8165b7` | FX button pages (Insert 1, Insert 2, FX I, FX II) name the track and its engine too (#108) | page UI |
| `b95c8b64` | Knobs either side of a centre fill from the centre (#110): kinds PK_BIP/PK_BIPST/PK_CENT via `ctr`, plus a held step's NUDGE and drum PITCH, the track/bar groove amounts and the shared LFO's amount | page UI |
| `fcbd80af`, `70ae951f` | Merge of PR #95 (the count-only click, `77035354` and its rebased `f8ad71b3`) | merge |
| `bae39331` | Merge of PR #98 (HOME's fine pattern length) | merge |
| `bff55113` | Merge of PR #106 (`fc92b568`) | merge |
| `7b2ba12f`, `54ca7e67` | Merge of PR #107 (`2ea27c18`, `4909a5b3`) | merge |

**Adaptations.** `seq.c`'s arp additions and the chord restore go in beside this tree's sequencer; the metronome change
is upstream's in `six_tick`. The knob changes map onto this tree's `knob_t`: `kname_raw` clamps and flags its list,
`kpar_val` marks lists and bipolar/centred kinds (this tree has no sample or slice kinds; `slot_knob_v` marks the
reverb's type, the phaser's STYLE/SYNC, juno's and the gate's lists and the delay/gate divisions, and this tree's
SETUP has AUDIO TO instead of upstream's THEME/CORES). The Steps bars are rebuilt on this tree's canvas cell drawing:
`steps_cell` split into `steps_cell_bg`/`steps_cell_fg`, `steps_lanes` assigns the stacked lanes, `draw_step_bars`
draws non-held bars behind cell text/marks and held bars solid white on top; the lane declarations sit below the
playhead hash key so `tests/lint_band_reads_test.py`'s Steps anchor stays intact. Tags use this tree's string helpers.
Scenarios adapted to this tree: `clickcount.xy` (no large-type section; host `expect metronome`/`countin`/`knobtext`),
`stopchord.xy` (`expect conddeg`), `modlearn.xy` (boot page Steps, no acid preset), `finepatlen.xy` (host `meter 3/4`
and boot page Steps), `steplengths.xy` (no large-type section, `tap SEQ` first), `kitholdflash.xy` (new lit/dark
expectations plus the GLO-held block); `seq_test` gained the upstream count-in and arp cases. Manual: count-only
CLICK, HOME's fine PAT LEN, converge/diverge/hi pedal, and the held kit's lit/blinking keys.

### A landing of its own

None. No audio-path DSP, store or flash-format change, and nothing needs a design or the owner's ear; no unit run.

### Not taken, with the reason

- **LOOM `8d687460`, `1b6f9ff2`** (release workflow pinning pi32v2 LLVM 23.1.8-2 and checking its archive sum): this tree
  has no `.github` release workflow, and its native toolchain pin is already 23.1.8-3 (`d56f36c2`). Revisit only if a
  release workflow is added.
- **LOOM `9c728964`, `84b5d46c`, `cfb34a6c`, `d0fe570b`** (Tulle on card samples, 16 grains, under-load grain cap, cold
  card tiles): Tulle is not one of this tree's curated engines, and the SD/card build and `base/lib/cards` are not
  vendored here. Revisit if Tulle or a card build is brought in as its own landing.
- **fm1-base `290bd39`** (card streams: a scattered reader's windows carry on, `cs_scat_has` without a divide):
  `base/lib/cards` is not vendored here and no card build is built. Revisit with a card build.
- **felucca-bsp**: nothing past `033f827`.

**Verification.** `make test` 456 in 59 s, all passed (a first run hit `lint-band-reads`'s Steps anchor after the
bars change; the declarations were moved below the page key and the test passes), `make check` clean, `dsp_hash`
1,137 cases / 0 differ / 0 new. Build `D677CDA2`: image
625,720 -> 627,708 B (+1,988), RAM code 38,964 B unchanged, `.data+.bss` 103,032 -> 103,064 B (+32), free SRAM
14,272 -> 14,240 B (-32); stacks unchanged (main 8,592 B, interrupt 5,184 B, CPU1 2,228 B). `make test-base` not run:
`base/` did not change.

## Round 2026-12-22: a held chord's OCT+ tie, Throws' filter and one-octave keys, Arrange's rows and the effect pages

Ranges read: LOOM `b95c8b64..b4040868` (5 commits: four changes and PR #111's merge), fm1-base `290bd39..290bd39`
(empty), felucca-bsp `033f827..033f827` (empty). On `sync-2026-12-22` from `2dd790ed`.

### Taken (LOOM)

| Sha | What | Kind |
|---|---|---|
| `a9afc75c` (PR #111, merge `f6b22ef3`) | Step record: a held melodic note or chord tied with **OCT+** through the next step (and each extra tap), without stamping the continuation; plain OCT+ / OCT− still move the cursor; manual and `steprectie.xy` | sequencer + page |
| `722db3c3` | Throws (#86, #115): the keys on one octave, each named with both lights (drums, melodic); **KNOB 4** is the master filter (`MS_MFILT`) with its LP/HP/off name, centre catch and MOD-lane target. Arrange's selected track filled in, Song and GLO's pages in white (#114). Insert 1's effect pick from dry and HOME-reset of its mix go to 100 % (127, not 79 %) (#112). Manual and `reset.xy` additions | page/UI + fix |
| `dc22dba4` | Arrange: the eight tracks 12 px apart, named T1..T8; COND, THROW and MOD side by side under them, each cell 39 px with its loop/step bar, mute struck through | page UI |
| `b4040868` | Effect pages (#113): the description clear of the picture and the effect's place at the foot; clearer descriptions in `gen_cards.py`, `S_S_KEYS` "'s sounds"; PRESETS says the effect's place in the list ("1/19 drive") | page UI + words |

**Adaptations.** The step-record tie writes through this tree's `pat_edit` gate (`step_rec_tie`), after comparing
`ui.srec_pat` with `cur_pat(trk)`, and its words use `EF_ORDER` (the same as `slot_effect`'s walk). Throws' KNOB 4 goes through
`mst_m` (on `mst_base`) and `throws_knobs`/`throws_knob`, with `knob_t.glb` giving the white bar; the master filter keeps
its centre catch and HOME reset. `draw_punch` uses this tree's `ui_t`/`ui_tb`/`ui_r` and BPE strings; `draw_arrange`
keeps `arrange_bar`, the pattern-content dots and the `drawn` snapshot, replacing the old separate COND, THROW and MOD
rows with upstream's three side-by-side cells (no bar on a "-" cell, as this tree draws none on a stopped track). The effect page's
description already wrapped at 38 here; the place line moved to the foot at y 88, the no-memory note stays at 74.
Tests updated: the scenarios expecting the old "EFFECT name" and Insert mix 79 % now expect "N/19 name" and 100 %;
`arrange_bars_test.py` reads the new rows and cells; `steprectie.xy` opens Steps as this fork boots on Arrange.
**Review fixes.** HOME reset keeps a send's return at its level default (100) and only gives the inserts 127;
Arrange's TEMPO and GROOVE bars are global (`glb`); the list bars draw through `cv_round` with actual colours; the
COND and THROW cells keep the pattern-content dots (beside the number, on the white of a selected cell); the
THROW track's own page stays latch-only in the manual; `mst_m` calls `mst_base`. Rebased on the GLO undo and play change: `make test` 463, `make check` clean, `dsp_hash` 1,148 / 0 differ; build `DD37BAD8`: image
629,392 B, free SRAM 14,232 B.

### A landing of its own

None. No audio-path DSP, store or flash-format change, and nothing needs a design or the owner's ear; no unit run.

### Not taken, with the reason

None. fm1-base and felucca-bsp had no commits past the reviewed heads.

**Verification.** `make test` 457 in 44 s, all passed; `make check` clean; `dsp_hash` 1,148 cases / 0 differ / 0 new.
Build `E630F557`: image 628,592 -> 629,260 B (+668), RAM code 38,964 B unchanged, `.data+.bss` 103,072 B unchanged,
free SRAM 14,232 B unchanged; stacks main 8,596 B, interrupt 5,188 B, CPU1 2,228 B. `make test-base` not run: `base/`
did not change.

## The flash windows back at 200 us (2026-12-22, a local change to `base/device` and `app/app.h`)

A save while playing over Bluetooth or the speaker flickered the keybed and button lights. The 2026-12-09 round (fm1-base
`c191340`, felucca-bsp `34a15b9`) had put the store's erases and page programs in 200 us interrupted windows for the 10 kHz
scan and USB audio; the 2026-12-12 round then took fm1-base `2f03579` / felucca-bsp `b0f067d` (1 ms erase windows,
whole-page programs unless a computer was on USB audio), and the restore's journal record had stayed on the update's
`ota_erase` / `ota_prog` (one 8-17 ms erase, whole-page programs). With the interrupts off that long the scan loses
frames and the mid and quarter LED levels and the glow flicker. This change puts `FLS_SLICE_NOW()` back to a constant
`200u`, removes `usb_audio_taken()` from `st_prog` and `plat_data_write` (always `fl_write_sliced`), and routes
`rs_rec_erase` / `rs_rec_prog` through `data_erase` / `fl_write_sliced` (the journal's sector checked against `ota_in_area`).
`tools/lint_flash_windows.py` (in `make lint`, `tests/lint_flash_windows_test.py` in `make test`) pins the policy; it
fails on the tree before this change. Not unit-verified: no install was asked for.

## Round 2026-12-23: buttons that reopen their page, Throws' three filters, scenes every 2 or 4 bars

Ranges read: LOOM `b4040868..764b1a09` (19 commits), fm1-base `290bd39..f5a9d4f` (4), felucca-bsp `033f827..3b42718`
(3). On `sync-2026-12-23` from `063771db`.

### Taken (LOOM)

| Sha | What | Kind |
|---|---|---|
| `ab1e4015` | Recording: a note held over a scene or pattern change gets its length in the pattern it was played in | sequencer fix |
| `d1eb0440` | MIDI out: a step's note-on still goes out when a key of the same note is let go just before it | sequencer fix |
| `45ef4ca2` | ALGORITHM past a MIDI track or THROW comes back to its page | page fix |
| `aa66ce18` | Each button reopens the page it had last, a second press its first; one Throws page; the step-record strip above the knobs and gone after REC | page/UI |
| `5162f00e`, `1e3a5e29`, `5c3c5916` | Throws: KNOB 2 to 4 are the drums', the melodic tracks' and the mix's filters; the top key throws at both groups | page/UI |
| `ab825b7c` | Project-wide pages, COND, THROW, WEAVE and MOD in one color; T6 a deeper green; Steps' beats bold; no sound's name on a kit's steps | page/UI |
| `3aeb8273`, `429759be`, `b3184b87` | GLO's KEYS hint names the track the keys play; ALGORITHM goes past MOD there; FX on COND or WEAVE says they take no effects | page/UI |
| `764b1a09` | SWITCH SCENES AT: 2 bars and 4 bars beside next bar and T1 end, counted from the start | sequencer + setting |
| `d5df7f17` | LFO: KNOB 4 turns through every knob a wave or a drift reaches, SEL on it lists them, START on LFO 2; the stored values are the same | page/UI |

**Adaptations.** HOME always opens Arrange, as here; a kit's latched steps never land on a remembered Throws.
`slot_hint` names fewer extras on GLO's pages, so the KEYS hint fits beside them. SWITCH SCENES AT: upstream's
`rsv[3]` bit 8 is `BT_FOLLOW` here, so 2 bars is the free bit 16 (`SCENES_AT_BARS`) and 4 bars that bit with `rsv[2]`'s
`SCENES_AT_END`; a build before it reads the next bar and T1's end. The look-ahead (`line_plan`), which upstream has
not, asks the same question as `six_tick`, so an early step 1 comes from the right pattern (`t_cue_bars_nudge`). The
text dump and songkit's `sceneat` know both. Sixteen scenarios that took a button for its first page say `forget`
first, a host command that clears the pages remembered. The LFO's list has 26 places, not 30 (`LX_EXT` is 4 here);
ALGORITHM on a row of it changes nothing (here it steps an insert's effect on such a row); SEL + a knob clears a step's
lock once the step's key is up, so `lfo_unlock` runs inside this tree's undo gate; the text dump names the module as well
as the start.

**Room.** With the LFO's list the image was over the app slot by 1,300 B. `tools/size_fns.py` now builds the note starts
(`synth_note_on` and what it calls, `hyb_pick_start`) and fourteen of the sequencer's and the patterns' occasional
functions for size, and `lfo_target_at` with the name helpers it shares. None runs every sample; a note's start runs once a
note in the audio interrupt: with sixteen voices starting together the slowest block's note part is 2.9 % before the round
and 3.7 to 4.5 % after it, the block 104.9 % and 107.2 to 108.0 %, no dropout.

### Taken (fm1-base)

| Sha | What | Kind |
|---|---|---|
| `4410400`, `f5a9d4f` | Bluetooth audio: the encoder set as agreed with each device, 44.1 kHz only; the log says why a set-up was refused | Bluetooth fix |

Its own tests pass; no device has been tried with it.

### Not taken, with the reason

| Sha | Why | Revisit |
|---|---|---|
| `105307fd`, `4ac0f959`; fm1-base `c4a7334`, `6cc9474`; felucca-bsp `c72d40e`, `e93100a` | the Sampler and m-apps need the SD card build | if this tree builds for the card |
| `1eacbe8b` | fixes to SFZ, which is not here | the same |
| `a6a83d3b` | the render's join here already catches a voice the second core takes late | if that join changes |
| felucca-bsp `3b42718` | fixes two tests that build and pass here | the next port of `usb.c` |
| `eeb941fd` | already on pi32v2 LLVM 23.1.8-4 | none |
| `bbc12a6c` | moves the `base` submodule only | none |

**Verification.** `make test` 474, all passed; `make check` clean; `dsp_hash` 1,148 cases / 0 differ / 0 new; `make test-base`
127, all passed (before the LFO and size commits, which leave `base/` alone). `record_test` and `livekey_midi` fail with
their fixes reversed. Image 626,580 -> 630,064 B (+3,484; 652 B of the slot free), RAM code 38,432 B, free SRAM 14,744 B; stacks main
8,620 B, interrupt 5,192 B, CPU1 2,228 B. On a unit two whole songs load as before (within 0.1 point), and the Bluetooth
set-up streams. Found there: with 4 bars chosen Arrange's footer named T1 end (the two share a stored bit); fixed after.

## Round 2026-12-24: the key scan in two halves, a kept USB port, and copex's whole range

Ranges read: LOOM `764b1a09..1e1f17d4` (6 commits), fm1-base `f5a9d4f..6469d98` (7), felucca-bsp `3b42718..c29b169`
(5). On `sync24-comb2` from `a8ff4678`, a branch an item, merged there.

### Taken

| Sha | What | Kind |
|---|---|---|
| felucca-bsp `7b1d4cb`; fm1-base `1d0a76a` (its TIMER5 part) | the key scan in two halves: one bit shifted for 9 columns in 11, the scan's bookkeeping inside the dim LEDs' pulse | CPU |
| LOOM `b733cd4c` (its USB part); fm1-base `3fd355f` (`plat_usb_alive`) | USB PORT is saved; a saved host starts after 3 s with no computer on the port | setting |
| LOOM `0bf82862` (its small loops) | the mix's and the output's loops take four or eight samples a turn, the output one pass; the same samples | CPU |
| LOOM `0bf82862`, fm1-base `1d0a76a` (`cache_ram_ways` 6) | 24 KB of the data cache as RAM: **in the tree, off** (`app/fm1.toml`); `tools/cache_ram_reach.py` fails a build whose second core reaches it | SRAM |
| LOOM `68b855fb`, fm1-base `b38f049`, felucca-bsp `689526b` | sines, exponentials and logarithms by the CPU's copex on the device, in our own headers (`qsin.h`, `qmath.h`, `fastmath.h`, `frames.h`, the h1 ports) | flash, SRAM |
| felucca-bsp `8224edc`, `8fbe1f5`, `c29b169` | `base/bsp/docs/ACCEL.md`, the chip's calculating hardware | documentation |
| pi32v2 LLVM 23.1.8-5 | the toolchain; `main` built with it is 23.1.8-4's image but for the build number | toolchain |

**Adaptations.** *Key scan:* our quarter level's phase advances in the second half; `lcd_tick` runs after the scan, since
a transfer's start is not known to fit the pulse. *USB PORT:* the bit is `rsv[9]` 2 (`USB_HOST_ON`), free here, so the
store's format is unchanged; turning the row to the value it has saves nothing but still switches the port. *Loops:*
`zero4` and the bus pair round up to four samples, `mix_l` / `mix_r` have the room; `fq_settle_join2` is
`fq_settle_join4`. *copex:* always on for the device, no `FM_COPEX`; the host keeps its formulas, so `dsp_hash` is
unchanged and the device's samples move by about 1e-6 or less, the quick sine's by its parabola's 0.1 %. Ranges read on a
unit (774,671 values): e^x within 2.5e-7 for -32 <= x < 32, ln x within 3e-7 + 2.5e-7 |ln x| for 2^-65 <= x < 2^63, sine
and cosine within 2.3e-7 to 64 turns; past them the results are wrong, so `qm_exp`, `qm_exp2`, `qm_log2` and `qm_tanh`
hold their argument, and a phase with no bound goes through `qsin_any`. `fm_tanf`, `fm_sin_pi` and the roots stay formulas.

**Measured** on a unit, the first minute of each song, one run a build, `main` twice (the two at most 0.18 apart):

| `aud all` | lexp dx | Rainy Sunday | loosechange | Cut Glass |
|---|---:|---:|---:|---:|
| `main` | 67.09, 66.91 | 60.46, 60.59 | 54.83, 54.82 | 52.81, 52.81 |
| the key scan alone | 66.37 | 59.69 | 54.19 | 52.29 |
| the quick sine alone | 66.78 | 60.26 | 54.65 | 52.49 |
| key scan, USB PORT, quick sine, copex's range | 65.93 | 59.72 | 54.08 | 52.04 |
| and the loops | 65.14 | 58.79 | 53.12 | 51.50 |
| and the rest of copex (build `31CE5268`) | **64.85** | **57.97** | **52.87** | **51.06** |
| `main` with 24 KB of cache as RAM | 66.68 | 60.41 | 54.77 | 52.39 |

No drop and no guard trip; lexp dx's stolen voices 63, 64 -> 36. The quick sine by copex is no faster a call than the
parabola (17 cycles against 15 to 16); without the turns' reduction it is 16 against 21 to 22.

**Size.** Image 629,160 -> 617,408 B (-11,752; 13,308 B of the slot free), RAM code 51,468 -> 49,708 B, free SRAM 10,320 ->
12,024 B; stacks main 8,616 B, interrupt 5,180 B, CPU1 2,264 B.

**Verification.** `make test` 489, all passed; `make check` clean; `dsp_hash` 1,156 cases / 0 differ; `make test-base` 128, all passed.
`usbport.xy` fails with the port's saving reversed.

### Not taken, with the reason

| Sha | Why | Revisit |
|---|---|---|
| fm1-base `5c168dd`, `6469d98` | the SBC encoder is this tree's own, already here | none |
| fm1-base `866a900`, LOOM `1e1f17d4` | both Bluetooth fixes are already here | none |
| LOOM `0bf82862`, the rest | the canvas of 40 rows and the hot code in RAM are here; its split-bus balancing is for tracks chosen before the render, and the voice queue here leaves one shared track at most | if the queue changes |
| LOOM `59ffc742` | the overload guard here allows for the blocks rendered ahead and takes inserts before voices | if the output ring changes |
| LOOM `15b34fbf`; fm1-base `ba4e27f`, `cd14718`; the card parts of `1d0a76a` and LOOM `b733cd4c` | the SD card build | if this tree builds for the card |

**The cache RAM's tones.** fm1-base's `device/audio_commit.c` records an audio buffer in this memory that came out with
tones at 1/4 and 1/8 of the rate. The cause is not in the published sources: no DMA and no job of the second core has that
buffer. A check on a unit (32 s: 2, 4 and 6 ways, every access width, both cores and the audio interrupt, with flash
reads and redraws) read about 17 million words with none wrong. Not covered: access while the flash is programmed. No DMA,
USB or flash buffer goes there (fm1-base `bc50247`, LOOM `b5d0fec5`), nor an audio buffer.

## Round 2026-12-24, the second: the radio's program packed, one project by itself, REC deletes a project, chords named

Ranges read: LOOM `1e1f17d4..98ba14c6`, fm1-base `6469d98..6701f09`. On `sync-24b` from `7bd1f1a3`, one commit an item.

### Taken

| Sha | What | Kind |
|---|---|---|
| fm1-base `2cd2458`, `6701f09`; LOOM `4854109d` | the radio's start-up program packed in the image, unpacked in the screen's canvas when the radio starts; the fix with it: TIMER5 stays masked until the radio's settle has the canvas back | flash |
| fm1-base `0dfb143`, and the restore half of `a214ed5` (round 2026-12-21's skip); LOOM `23536289` | one project of a backup by itself: saved to a file, or restored to the slot chosen, everything else as it is | backup, tool |
| LOOM `33d9ff05` | PROJECTS: REC deletes the project chosen, asked first | page |
| LOOM `08fea462`, `e59b900c`, `73a42b35`, `99fea919`, `b54822ed` (`ca3ddbd5`, #136) | one finder names chords on COND, Steps, the step's chord and held Strum: any chord but the key's own triad (Cm in C major), 9 and m9, the root from the lowest note up, whatever order the notes came in; COND read out by the screen reader | page |
| LOOM `2b0f32c3` (#136) | Players shows the notes the track holds, on its keyboard, its line and the keys, whoever plays them; a MIDI track's, the notes sent | page |

**Adaptations.** *The radio's program:* 5,795 B, 2,504 B packed by the packer the boot's packing uses. Upstream lends
`cv_px`; here that is a pointer that moves, so the lender is the canvas itself (`cv_mem`, 40 rows, 19,200 B; the
unpacking needs 6,436 B). An unpacking that fails its CRC leaves the radio off (`BLE_FAILED`), as upstream's does: the
Bluetooth audio list then says CONNECTING and nothing else on the FM-1 changes.

*One project by itself:* a backup record may say "left out" (length `0xFFFF`), and a restore keeps that object; until now
a missing object meant an absent one. The magic, the backup's version (4, 2 and 3 still taken) and the proof are as they
were. The tool makes the image on the computer, whole and of this tree's version, whatever version the file has, so an
older project's objects arrive as they were saved and convert when opened, by their own container version. A firmware from
before this refuses such an image at the first left-out record (code 4), with nothing changed. A restore that keeps
objects may need more room than the pool has: refused before the question, code 14. Upstream's page is taken with our
`app/web/backup/parts.js` (no samples); this tree publishes no page, so what a user runs is `tools/project_backup.py`.
Upstream's `APP_BACKUP_ELSEWHERE` (objects on the card) is not taken. What does not travel with a project: the user
presets and kits its sounds were taken from; the sounds do.

*REC deletes:* eight slots in our flash store, no card. The question says when it is the open project's, and when that
has edits not saved, which go with it; upstream asks the same of every one. The project used last opens then, unless
this build cannot read it: a new project in the slot instead. The list stays where it is, by the question not being the
row's (`pend_list`). Object 0 goes first, so a cut leaves no half project; in the pooled store one in the middle of its
erases can leave that object's older copy, and the project as saved before.

*Chord names:* the masks and the finder in `seq/chords.h`, the words in `pages.c`; our cells keep their own rule for a
quality too wide for a cell. *Players' notes:* taken with the rest of `drawn` once a frame under the lock, not read live
(`tools/lint_band_reads.py`), and the arp's light still eases out. `synth_trk_held` is upstream's but for a voice being
taken: it counts the note waiting, which is this track's, where upstream shows nothing for the fade's few ms. It is read
by the UI alone; no render code changed. Large type is gone here, so its half of the change and of the scenarios is left
out; upstream's `chordline` command is `expect playline`.

**Size.** Image 616,940 -> 615,696 B (-1,244): the radio's program -3,072, one project +428, REC +508, chord names and
Players +892. Free SRAM 12,560 -> 12,552 B, RAM code 48,796 B unchanged.

**Verification.** `make build`, `make check` and `make test` (501, all passed); `dsp_hash` 1,167 cases, 0 differ; the host
builds with `FM1B_BT_AUDIO_SIM=1` and without. `base/`'s backup, boot-packing and Bluetooth suites passed on their own;
`make test-base` whole is for the branch this is merged into. Host only, no unit.

**A unit must check**, none of it done: the radio starting after a power-on and after an install, with the FM-1 paired
and Bluetooth audio taken up again; the screen right after the radio starts (the canvas is lent to it); one project
restored to another slot from a backup of before container version 3, and the open project's; REC's question and a
project deleted; `aud all` as before, since no render code changed.

### Not taken, with the reason

| Sha | Why | Revisit |
|---|---|---|
| LOOM `ad2f6efc`, LOOP BAR (#135), with its changes to `pat_loop`, `next_pos` and `pat_copy` | not chosen for this round; the sequencer changes serve only a loop of bars, and nothing here sets one (`project.c` clears an old project's) | the to-do's row |
| LOOM `ad2f6efc`, a picked sample names its track (#132) | no engine here has a sample to pick | none |
| LOOM `ad2f6efc`, the version on the startup screen (#131) | the splash here is its own (`app/splash.c`); the version is on SETTINGS | none |
| LOOM `ad2f6efc`, `sd_wake` in the standard build (#133); fm1-base `52be428` | the panel's traffic can leave an SD card in the FM-1 unreadable for a card firmware installed next, until a power-off. This build has that effect too, but no use for a card; the wake is commands before the panel's first, up to about a second with a slow card | the to-do's row |
| LOOM `2dfd4c5e`, the installer and an unreadable card; Add LOOM-8's sounds (#133); SFZ folders (#134) | the card build's pages | if this tree builds for the card |
| LOOM `7201b723` | the test of the card samples page | the same |
| LOOM `98ba14c6` | a browser test's wait; the page's test here (`base/tests/backup_page_test.mjs`) opens no browser | none |
| fm1-base `13612d3` (skipped in round 2026-12-19b until `a214ed5`) | silences a gcc warning; the tests here build with clang, and each cut calls `setjmp` anew | if the tests build with gcc |

## Next check

**The 2026-11-27 round is not closed**: five loose ends from it and the two rounds before it come
first — the kit-pitch fix's test, the hybrid voice that ends on its own past ~10 s, `bt_audio_jobs`, the web
emulator's Google Fonts, and the 2026-11-20 round's unit checks. They are the to-do's "Upstream sync close-out" rows
([TODO](../reson8/TODO.md)); the round closes when the last of them is done or recorded as not wanted.

**Where the five stand, 2026-11-28:** (1) done — `kitpitch_full.xy` fails on the pre-fix order and passes now; (2)
answered — the instrument's own decay against the hybrid's absolute end floor, not a fault, no code changed; (3) done —
`bt_audio_jobs` recorded as not wanted, and the build refuses it with the reason; (4) done — the page links the bundled
fonts and `outside-hosts` keeps it so, a web build and `emu` passed; (5)'s host half done — `cond_leds.xy` drives
df257fe's lighting through the new `expect keys` — and its device run done, 2026-11-28: unit 1 backed up first, the
boot log's `clock boot sys 02`, rails `0B 1B now 0B 1B x0` and `power boot FB 44 A5 C0 fix 0` read, and a `0xFA`/`0xF8`
clock in from the host accepted (the transport started and ran on). What the unit cannot show is the *followed* tempo
(the screen reader prints the stored one), so `a024909`'s steadiness is the owner's ear, not a round item. The round
closes on that. Record: `../../FM1-HISTORY.md` 2026-11-28.

**The 2026-11-29 round is read and triaged** (above; the markers moved the same day), and **all but one of it has
landed**: the four commits the effects list was planned on are inside landing 2 (2026-11-30), the two fixes are in
`main` (2026-11-29), and the `base/` sync of fm1-base's backup versions is vendored. Its last, **`e8292bc`** (the
keys on time), landed in `main` 2026-12-01. The round's numbers, as they landed, are in its own section
above and in [the landing's record](../reson8/56-effects-list.md).

**The 2026-11-30 round is read, triaged and, for its fixes, landed** (above): the restore's question told apart
(`97bb325`), a pooled restore staged before the question (`b90ad47`, `4f80239`), the diatonic follow at degree 0
(`e3a4e30`) and the LFO's speed and the inserts' mixes as CCs (`1cd78b6`). The range's features are the capability
programme's now, not the round's: the USB audio band, the mirror, the panel clock and the mod env's knob order are rows
in [53](../reson8/53-upstream-capability-programme.md) and in [the to-do](../reson8/TODO.md), each with its decision.
The previous round's **`e8292bc`** landed in `main` 2026-12-01.

**The 2026-12-01 round is read, triaged and its two fixes taken** (above); the wavetables' move is a to-do row.

**The 2026-12-03 round is read, triaged and taken** (above), on branch `sync-2026-12-03`.

**The 2026-12-04 round (LOOM's v0.23) is read, triaged and taken** (above), on branch `sync-2026-12-04`.

**The 2026-12-06 round (LOOM's v0.25, fm1-base `4860f8c`) is read and taken whole** (above), on branch `sync-2026-12-05b`.

**The 2026-12-05 round (LOOM's v0.24) is read, triaged and taken** (above), on branch `sync-2026-12-05`; its two
landings (the variable patterns, a track's group) are the to-do's.

**The 2026-12-07 round (LOOM's three commits after `v0.25`, fm1-base `94bfb85`) is in `main`** (above): its two
scenarios fail on the tree before it, and the backlight it vendors has no page
here yet ([the to-do](../reson8/TODO.md)).

**The 2026-12-09 round (upstream's card build; the sustain pedal, the panic, USB audio over flash writes) is read and
taken** (above), in `main` (`55de5e66`, the merge of `sync-2026-12-09`); its USB audio fix is measured on a unit (above: 168 missed packets over
12 saves on `main`, 0 here).

**The 2026-12-11 round (LOOM's v0.30 and its "Both builds" five) is read and taken** (above), in `main`.

**The 2026-12-12 round (LOOM's v0.31-v0.34, fm1-base to `f5e3afd`, felucca-bsp to `135fe4b`) is read and taken**
(above), on branch `sync-2026-12-12`; its unit check (the SETTINGS walk in the device tools, a save with and without USB
audio taken, a hub) is the to-do's.

**The 2026-12-13 round (LOOM `397436b2`, fm1-base `a62027d`, the BSP's head unchanged) is read and taken** (above), on
branch `sync-2026-12-13`: the chord a song keeps across a scene's bar lines. Its one card commit per repository is the
card build's and stays skipped. Not on a unit yet; nothing in it needs a measurement.

**Round 2026-12-14** reviewed LOOM through `3a83d535` and merged the selected changes in `e1ef0848`.
Both platform heads are unchanged. The five sequencer ports
remain open. Timestamped MIDI input has its own revisit condition above.

**Round 2026-12-16** reviewed LOOM through `800b5ee7` and fm1-base through `72e48cb`; its ports are in
`main` (`548a81b7`), and what it leaves is [81](../reson8/81-loom-v037-programme.md).

**Round 2026-12-18** reviewed LOOM through `9f5b9e36`, fm1-base through `aa90426` and felucca-bsp through `e825882`
(above).

**Round 2026-12-19** reviewed LOOM through `81f24644`, fm1-base through `0dfcbf5` and felucca-bsp through `033f827`
(above). The delay at half rate is the to-do's.

**Round 2026-12-19b** reviewed LOOM through `f32732eb` and fm1-base through `3a13209`; felucca-bsp had nothing past
`033f827` (above). `624c6806`'s SYNC and look-ahead landed after it (above). LOOM's fetch needs
`--no-recurse-submodules`: its `base` submodule can name an fm1-base commit the plain fetch refuses.

**Round 2026-12-22** reviewed LOOM through `b4040868` (above), on branch `sync-2026-12-22`; fm1-base and felucca-bsp
are unchanged at `290bd39` and `033f827`.

**Round 2026-12-23** reviewed LOOM through `764b1a09`, fm1-base through `f5a9d4f` and felucca-bsp through `3b42718`
(above), on branch `sync-2026-12-23`.

**Round 2026-12-24** reviewed LOOM through `1e1f17d4`, fm1-base through `6469d98` and felucca-bsp through `c29b169`
(above).

**Round 2026-12-24, the second** reviewed LOOM through `98ba14c6` and fm1-base through `6701f09` (above), on branch
`sync-24b`; felucca-bsp had nothing past `c29b169`.

```sh
git -C ../fm1-loom fetch --no-recurse-submodules origin && git -C ../fm1-loom log --oneline 98ba14c6..origin/main
git -C ../fm1-base fetch origin && git -C ../fm1-base log --oneline 6701f09..origin/main
git -C ../fm1-base/bsp fetch origin && git -C ../fm1-base/bsp log --oneline c29b169..origin/main
```

Run the round as [Running a round](#running-a-round-lets-sync) says. A round with nothing taken moves "Reviewed to"
alone — that is the point of keeping them apart.

**On watch:** nothing. (The sliced sector erase, watched since 2026-11-24, is on here and in upstream's standard build;
round 2026-12-16 retired it.)

## `072cca2`, the lock ramps once a block (landing 3, 2026-12-01)

Ported on branch `lock-ramps`, merged into `main` (2026-12-01) ([61](../reson8/61-lock-ramps.md), the spec and plan under `docs/superpowers/`).

- **Source:** upstream LOOM `072cca2` ("pattern locks that ramp without cutting the render into stretches"), read in `../fm1-loom`.
- **Path mapping:** `app/seq/seq.c`, `app/seq/seq.h`, `app/host.c`, `tests/host/seq_test.c`, each to the same path.
- **Adaptations:** no `RT_MOD` branch and no `mod_update` (this tree had no MOD lanes yet; **both in since landing 6**, 2026-12-05, once a block, as upstream's);
  the look-ahead's `k == 0` call (the queue's first call at the block's frame 0 is `la_play(0)`, so a ramp puts once a block in the
  look-ahead and in the live path alike, and `lookahead_test.sh` checks that the two agree); `seqbench` makes the `k == 0` call every
  256 frames; the host's `work_subs` counter (`16a17f53`) to see the stretches. The fallback of spec §3 (stepping targets keeping the
  chunk, Task 6b) was **not** needed: no class failed click.
- **Verification:** `seq_test` (`t_locks` through `mrun`; the no-cut check, failing before the port: 23 against 87 stretches a
  sixteenth), `lookahead_test.sh` (a MIDI track's E1 ramp, off and on agree, 149 CCs a run), `tools/ramp_compare.py` over
  `tools/demos/ramps.py`'s 32 classes (32 of 32 with `--lag-model`; S5 and B1 fail -40 dB without it, by the designed lag, the owner's
  ruling on the level classes), the host's load and the unit's means (61 §4, §5).
- **Not ported / left:** the shared LFO's rate follows the stretch cuts (`synth.c:1870`), found by these renders: a to-do row (fixed 2026-12-06).

## `2e963287` + `2d9b824a`'s plate half, the plate's tail (landing 1 of 81, 2026-12-16)

**Source.** LOOM `2e963287` (`RV_COMB_STEP` and `RV_AP_STEP` read through `pl_get` and write through `pl_put`) and
`2d9b824a`'s plate half (the half-float codec: sign, a 5-bit exponent offset by 100, ten bits of fraction, rounded;
under 2^-17 nothing, from 32 the largest word). Design, plan and figures: [82](../reson8/82-plate-tail.md).
**Ported to** for LOOM gains both, above.

**Path mapping.** `app/dsp/efx.c`'s plate (`efx_reverb_t`, `pc` passed in) → `app/dsp/fx.c` `do_reverb` on
`fxslot_t`: `pc` → `f->pc`, `f->line` → `f->rv`. Upstream's names stay: `pl_get`, `pl_put`, the macros' `k_` and `q_`.

**Adaptations.**

- The codec is written in fewer operations with the same bits: the read sign-extends, shifts by 13, masks and adds
  the exponent's offset; the write keeps the rounded magnitude whole and compares it for the floor and the ceiling.
  `fx_test` checks it against upstream's literal forms (kept there as the oracle) on all 65,536 words and all 2^32
  float bit patterns: 0 differ. Upstream's literal codec, built as a measurement (`plate-tail-A`, never merged), was
  dearer on unit 1 on every song.
- Ours had `fb2k` and `yk`, the lag path's feedback and send pre-scaled to the int16 line; they go. The lag lines are
  upstream's as they are.
- The sample loop is split on `lag` (`rv_loop`, an `always_inline` body with a const `lagged`, `cho_loop`'s shape):
  bit-identical (`dsp_hash` 0 differ), kept on the owner's word for its figure on an insert.

**Verification.** `fx_test`'s three new blocks: the words (above), the tail on time and a block behind (at the
defaults -16.2 -31.7 -46.1 -59.5 dB at 0.5 .. 2.0 s and asleep at 4.10 s, where the int16 line was silent by 2.0 s
and asleep at 2.20), and the lag's bar raised to 60 dB (52.4 → 63.5). `dsp_hash`: two cases added on the parent
(765 → 767, none moved), then exactly the seven plate cases moved by design. On unit 1 the plate costs +2.2 to +4.9
points of `aud all` while it plays (82 has the table, the idle figures and the long runs).

**Not ported.** `2d9b824a`'s jet and deep half: landing 6. `54cb5157` (PR #82's dedup of the lag's writes, the same
bits): parked with PR #82. `size_fns.py`'s hunk: this tree has no `efx_phaser` or `big_run` in COLD.

## `3e210782`, the drum filter envelope (landing 2 of 81, 2026-12-16)

**Source.** LOOM `3e210782` (each drum's filter attack and decay, `key_fenv`, the Filter env page, the Amp env rename,
`draw_key_fenv`, a kit's CC 73 and 72 gone) and `12fb38fb`'s drumline half. Design, plan and figures:
[83](../reson8/83-drum-filter-envelope.md). **Ported to** for LOOM gains `3e210782`, its GLO-held hunks with `f363ceec`,
and its float voice form, not `12fb38fb`'s 4-byte one.

**Path mapping.** The same paths: `app/synth.h`, `app/synth.c`, `app/dsp/drumline.c`, `app/project.c`, `app/pages.c`,
`app/ui.c`, `app/midicc.c`, `app/host.c`, `app/dump.c`, `tests/` and `docs/MANUAL.md`. Upstream's names stay: `TP_DFE0`,
`TP_DFE`, `DFE_A`, `DFE_D`, `DFE_N`, `dfe_defaults`, `key_fenv`, `featt`, `fedec`, `feg`, `draw_key_fenv`, `fenv_moves`.

**Adaptations.**

- The float form's 12 B a voice (`dvoice_t` 256 → 268 B, `drumline_t` 2,224 B) sit within the kits' `DRUMLINE_BYTES`
  reservation of 2,240 B, so they cost no SRAM. The tree's `NTP`-sized arrays grow 22 B each: 928 B of SRAM, taken by the
  owner with upstream's `par[]` layout.
- `own` guards the default path and `feg`'s store: with the filter's envelope as amp the cutoff term is today's
  `0.5 * (e0 + e1)`, so the default is bit-identical, and the store is paid only by a voice that uses it. Upstream
  always uses `0.5 * (feg + f1)`.
- `NTP_LOCK2` and `DK_D1` bounded at `TP_DFE0` (the 22 ids are not lockable through the synth's tables, as upstream's).
  `NTP_ME` names the mod envelopes' count in place of `NTP - TP_ME0`. `tp_dkey(p) >= 0` for the kit-key tests where this
  tree spelled `tp_is_dkey(p) || tp_is_dknob2(p)`. A kit's `TP_A..TP_R` are refused as MOD targets (their page is gone).
- The SETG stride under [54](../reson8/54-store-rules.md)'s standing exception (the seventh case), with `tracks_from`'s
  envelope guard (`menv_defaults` only for a stride at or below `TP_ME0`) and the current stride's stream used up.
- The kits' carrier bits, where upstream grows the kit element by 22 B: the presets object holds 3,692 of 3,840 B, and
  upstream's 22 B an element (3,868 B) or a section (3,884 B) does not fit. The values go in the top bits of the drum's
  own bytes: the flag in `DP_MODEL`, the attack in `DP_K1..K4` and knobs 5..7, `127 - decay` in knob 8, `DP_RANDOM`,
  `DP_MODE`, `DP_ATTACK`, `DP_HOLD`, `DP_LAG` and `DP_FTYPE`. **No bit goes where the parent would play it louder:** not
  `DP_VOLUME`, `DP_PAN`, `DP_DECAY`, `DP_CUT`, `DP_RES`, `DP_FENV`, `DP_DRIVE` nor the sends. Old kits load neutral.
  `KIT_IMG` is upstream's 315 + 22 bytes.
- `project_band_apply` copies the 22 bytes into T1, for parity with KIT (no test of its own).
- Our drawing helpers: `hash_u` for `hash_tag`, `cv_blit(0, MAIN_Y)` for `main_blit`, `ui.in.dsound` for `ui.dsound`,
  `env_paint` inlined as `draw_key_env`'s tint-and-pen loop. The footer is unchanged (the generic kit footer).
- The scenario's undo is HOME + OCT-, this tree's undo gesture, where upstream's has HOME + REC.
- Four lint rules (`tools/lint_param_ranges.py`) so the next appended id cannot repeat the open-ended bounds and
  a kit copied without its envelope defaults.

**Verification.** `dsp_hash` 768 → 778: 0 differ, 10 new (`drum fenv` {lp, hp, bp} × {decay, attack, both} and `amp
off`). `make test` 376, `make check` clean. The tests failing first, the budgets at each checkpoint (image 611,340 →
612,840 B, free SRAM 12,960 → 12,032 B, stacks unchanged but main +24 B) and the final review's seven fixes are in 83. On
unit 1 the stress pair (every drum filtered) is +0.08 points of `aud all` with an envelope of its own against as amp;
`ring … under` 0 on every run but rainysunday (2 drops, P's 1, accepted by the owner).

**Not ported.** The GLO-held hunks with `f363ceec`; `12fb38fb`'s 4-byte voice (the owner chose the float form);
`presets_image` (this tree has no such loop); `format38.*` and `format38.xy` (no LOOM store is read here); the web
presets and `kitdata.json` (upstream's emulator's); acid's page name (`is_acid`'s "Envelope"; no acid here).

## `a552ed2e`, the time signature (landing 3 of 81, 2026-12-17)

**Source.** LOOM `a552ed2e` (the project's time signature on HOME's SEL list; patterns of whole bars resized with it;
song slots, the next bar, FILL, risers, the count-in and the click count its bars). Design, plan and figures:
[84](../reson8/84-time-signature.md). Branch `loom-meter` from `main` `d07ade53`; landing 3 is `abb150e4..38c76ca9` (not yet
merged). **Ported to** for LOOM gains `a552ed2e`, above.

**Path mapping.** The same paths: `app/seq/pattern.h`, `pattern.c`, `seq.c`, `seq.h`, `app/pages.c`, `app/ui.c`,
`app/project.c`, `app/host.c`, `app/dump.c`, `tests/` and `docs/MANUAL.md`. Upstream's names stay: `MET_*`, `METER_SIX`,
`METER_MAX`, `meter_of`, `meter_beat`, `lens_t`, `lens_get`, `meter_len`, `meter_fit`, `bar_steps`, `seq_bar_six`, `in_bar`,
`A_METER`, `METER_NAME`.

**Adaptations.**

- One meter a sixteenth: `bar_now` reads the latched `seq_t.meter`, where upstream reads the stored byte, because our
  look-ahead predicts bar lines. The latch drops every track's `sw_pat` and `mute_ov` and puts whole-bar tracks and the
  playing MOD pattern back on the new bars (`meter_latch`; `grid_place` factored out of `resync`), only when the bar's
  length changes.
- The look-ahead follows the bar: `on_line` in `fire_step` and `line_plan` in place of 384 ticks and `& 15u`; the looped
  change's jump counted as `six_tick` counts it, `cl_len` gone. Round R's SPP port (`bar = 16`, `bars_in * 32`) and
  `tick0` take `bar_now`.
- An exact undo (`UARR_METER`), where upstream's re-fit gives 144 for a 256-step pattern: an image of every length
  (`lens_get`, 96 B) and the song in one U_ARR stage; lengths written before the meter, behind compiler barriers.
- `song_t.meter` in the byte that was `rsv[0]`; `patterns_clamp` and the dump; the host's `meter N/D`, `rawmeter`,
  `expect smeter`, `expect wvlenP`, `bars` and `seqbench` in the signature's bars.
- No meter drawing in `arrange_large` (large type is off here). `PAT LEN` past 64 and WEAVE's by the bar, CLEAR SONG keeps
  the meter, Arrange names a meter that is not 4/4 (upstream's).
- A lint: `tools/lint_seq_clock.py` rule (d), no bar of 16 in `seq.c` outside `bar_now` and `bar_steps`.

**Verification.** `t_meter` (upstream's, plus `lens_set`), `t_meter_ahead` (ours, cases (a) to (n), each red first),
`meter.xy` and `meter_undo.xy`, the store case, the look-ahead test's third leg, the lint's fixtures. `dsp_hash`: 1,030
cases, 0 differ, 0 new. The 4/4 WAV gate: five songs and the control byte-identical to `d07ade53`. Image +2,304 B, free
SRAM −96 B, RAM code 0, stacks unchanged but main +4 B. 390 tests.

**Not ported.** `app/render.c`, `app/web.c` and `app/web/export/render.js` (the MIDI file export; no counterpart here).

## No pattern, `c69dfbf0` and its four (landing 4 of 81, 2026-12-17)

**Source.** LOOM `c69dfbf0` ("-", no pattern, in a scene), `2a46ab6c` (Steps with "-"), `d1f1981d` and `571b4a3e` (Steps'
"No pattern" sentence and its buffer), `44dbf976`'s reader part (`sp_main` and `nopat.xy`) and `5f072357`'s manual
sentence. Design, plan and figures: [85](../reson8/85-no-pattern.md). Landing 4 is `38c76ca9..83ed60c1` on `loom-meter`
(not yet merged). **Ported to** for LOOM gains all five, above.

**Path mapping.** The same paths as landing 3, plus `tests/scenarios/nopat.xy` (upstream's) and `nopat_edits.xy` (ours).
Upstream's names stay: `PAT_NONE`, `trk_off`, `none`, `pat_none`, `pattern_step`.

**Adaptations.**

- `step_at` gives a stopped track `NEVER`, in place of upstream's four call sites. `seq_trk_t` 376 → 380 B.
- The look-ahead predicts the stop: `line_plan` returns the tracks the line stops, `fire_step` gives such a step
  `mute_ov = 3` and no `sw_pat` (no note, no ghost), and the line block cancels a restart only when the stopped state is
  unchanged. Nothing is recorded into a stopped track and `fire_fills` skips it.
- **Every pattern edit through `pat_edit`** (owner, R11), where upstream refuses per entry point: `undo_keep` is gone,
  `tpat()` is const, and `tools/lint_pattern_none.py` fails a pattern write that bypasses the gate (waivers say why).
- A kit's sound pages on "-" play the kit and refuse writes (owner, R12), as upstream's Steps page does.
- `pattern_step` takes `undo_aside` (picks are performance) and a take goes on into the pattern picked; `scene_follow`
  and `scene_go` read "-"; the store keeps `PAT_NONE` on tracks 1 to 8; the dump prints `-`; the host's `scenedef`,
  `rawscenepat` and `expect cueT`.
- Free play's timing is upstream's (owner, R6). `nopat.xy` leaves out upstream's `turn SELECT 1` after HOME (our
  simulator starts on Arrange and HOME goes to Song). `latch.xy` loses one no-op turn.

**Verification.** `t_nopat` (a) to (i), `nopat.xy`, `nopat_edits.xy` (each guard red without it), the store case,
`lint_pattern_none_test.py`. `dsp_hash`: 1,030 cases, 0 differ, 0 new. The 4/4 WAV gate again: five songs and the control
identical. Image +2,296 B on landing 3 (+4,600 B on the base), free SRAM −32 B (−128 B), RAM code 0, stacks unchanged. 393
tests.

**Not ported.** The MIDI-export hunks of `c69dfbf0` (`app/render.c`, `app/web.c`, `app/web/export/render.js`);
`44dbf976`'s card parts (a card's comma, large type's pill), already in round R.

## `024298d7`, Euclid (landing 5 of 81, 2026-12-17)

**Source.** LOOM `024298d7` (Euclid, SEQ's third page: the lane, the sequencer's hits, ROTATE, DOUBLE and the page),
`5ecfceaa` (KNOB 3 is OFFSET), `a675e8a1` (one signedness in `kit_emit`) and `9599d5d2`'s Euclid part (the help card,
`draw_euclid`'s line and the reader's strings). Design, plan and figures: [86](../reson8/86-euclid.md). Branch
`euclid` off `main` `652f3218`: `0fb8d4a3..0ee6a1f9`, merged as `92936e90`. **Ported to** for LOOM gains all four,
above.

**Path mapping.** The same paths: `app/seq/pattern.h`, `app/seq/seq.c`, `app/seq/seq.h`, `app/host.c`, `app/pages.c`,
`app/ui.c`, `app/project.c`, `app/dump.c`, `tests/` and `docs/MANUAL.md`. Upstream's names stay: `LANE_EUC`, `EU_AT`,
`EU_PULSES`, `EU_LEN`, `EU_ROT`, `EU_VEL`, `EU_NOTE`, `EU_MAX`, `eu_hit`, `eu_at`, `eu_lane`, `eu_v`, `eu_on`,
`eu_knob`, `draw_euclid`, `P_EUC`. Ours: `lane_byte`, `eu_any`, `eu_k`, `eu_lane_now`, `eu_mask`, `eu_rotate`,
`xl_lane`/`xl_dead`/`xl_room`/`xl_stage` (`UXL_KIND`), `tools/lint_lane_bytes.py`, `tools/demos/euclid_trial.py`.

**Adaptations (design §4 seams).**

- The lane is stored and clamped as §2 says; `lane_byte` keeps every 255/256-step count or place in the byte;
  `patterns_clamp` drops bad lanes and fields; the dump and host words follow ours.
- Design option B: `lane_masks_make` sets `eu_any`; `eu_at` caches the lane index in `tr->eu_k`; `eu_lane_now`
  rechecks the cached lane and rescans only when it moved. `eu_mask` bit 0 also carries a synth's Euclid note.
- A sound with a drum length of its own judges and plays its hits from its own step (`kit_step`'s own-length loop and
  `fire_sub`'s `alone` branch), and `apply_locks` returns an unlocked lane to the knob on a Euclid hit.
- The page is table-driven (`PAGES[P_EUC]`); PRESET picks the pattern; a kit's black keys pick the sound; the footer
  is ours; the Steps outlines and their hash are ours; the reader's lines include "Euclid works on T1 to T8." for
  T9/T10, FX and WEAVE and "Turn PRESET to choose." on "-".
- ROTATE writes the preview's total in `mv_put`, and restores the old offset after a refused preview, because our
  `mv_put` rebuilds the preview from the stage.
- A sound change across kinds drops the track's Euclid lanes in the `U_XL` stage (`UXL_KIND`); same-kind changes stage
  only locks and never count Euclid against undo room. `pat_first_empty` sees a Euclid lane; `UNDO_LANES` is 26;
  `act_double` doubles a pattern-length entry's PULSES with OFFSET kept.
- Our test tools: host `euc` bounds (T1..T8, LENGTH ≤ 64, VELOCITY/NOTE ≤ 127), `expect euc`, `noteons`, the `euc`
  dump line; `tools/demos/euclid_trial.py` and `harbor-euc`/`harbor-hits` build the unit trial's scores from
  `harbor.xy` (LENGTH "pattern", VELOCITY none, densities scaled to each 64-step pattern; T6 5/16 on its non-empty
  patterns).

**Verification.** `make test` 400 passed, `make check` clean, `dsp_hash` 1,030 cases 0 differ. Scenarios
`euclid_store.xy`, `euclid.xy`, `euclid_dlen.xy`, `euclid_page.xy`, `euclidrot.xy`, `euclid_edits.xy`; `seq_test`'s
Euclid cases; `tests/host/euclid_trial_test.py`; `lane_loops_test.py`, `lane_steps_test.py`, `layout_sweep.py` and
`mod_targets_test.py` updated. Budgets from parent `618,616` to tip `622,096` B: +3,480 B image, free SRAM −320 B,
main stack +144 B, interrupt stack +4 B, CPU1 unchanged. Unit 1 (R `AD1F87D1` vs E `CB1D1156`, 60 s runs): long_exp
E 73.11 vs R 73.10 (+0.01), rainysunday 78.21 vs 78.71 (−0.50), harbor 59.09 vs 58.93 (+0.16), harbor-euc 64.22 vs
harbor-hits 64.15 (+0.07), all within ε 0.2; harbor-euc clean (guard 0, drops 0, `ring … under` 0, heals 0);
harbor-euc − harbor +5.13 points (the added voices). The unit was restored to `045A1CBD` with the start store byte for
byte.

**Not ported.** `app/render.c`, `app/web.c`/`app/web/export/render.js`, `tests/host/export_web.mjs`,
`tests/scenarios/export_midi.xy` (no file export here) and `tools/gen_cards.py` (help cards come from `app/pages.c`'s
`CARD[]`). The reader's `render.c` export line and `render.c`'s Euclid hunk are n/a.

## `d3c06339` and `4734f38f`, the gate and the phaser's jet and deep (landing 6 of 81, 2026-12-18)

**Source.** LOOM `d3c06339` (the gate: its catalog row, `ins_one`'s `EF_GATE`, `efx_gate_levels`, the patterns,
`efx_song`, `song_place`, `seq_song_six`, the page's picture, the rate as a division), `1f4220d1`'s gate (its timing
test, scenario, manual and credit), `7c312d88`'s order (the gate beside the tremolo), `1158c677` (CC 20's values over
twenty ids), `d1550a29` (the timing test without libm), `4734f38f` (the phaser's STYLE and SYNC, `efx_jet`, `efx_need`
by style, NO MEMORY), `2d9b824a`'s jet half (its numbers and states as locals, linear taps) and `11ef00c0` (`efx_jet`
at -O2). The kernels are frozen at `800b5ee7` in `tests/host/efx_ins_ref`. Design, plan and figures:
[88](../reson8/88-gate-and-jet.md). Branch `gate-jet` off `main` `02356478`, rebased onto `454c244b`
(`c9772a23..9edcd2a7`), merged as `ad1c3590`. **Ported to** for LOOM gains all eight, above.

**Path mapping.** Upstream's `app/dsp/efx.c` kernels → `app/dsp/efx_ins.c` (`gate()`, `jet()`, `jet_run`, `GT_LV`,
`GT_PAT`, `EFX_GATE_N`, `efx_gate_levels`, `JET_TYPE`, `JET_IN`, `jet_tap`); its catalog → `app/dsp/efx.c` and
`efx.h`; `engine.c`'s `song_place` and `efx_song` → `app/engine.c`; `seq.c`'s `seq_song_six` → `app/seq/seq.c`;
synth.c's `slot_info` names (`PH_STYLE_N`, `PH_SYNC_N`) → `app/dsp/efx.c` `efx_extra_name`; `ui.c`'s `slot_turn` hunk
→ `app/ui.c`; the page's picture → `app/pages.c`. Upstream's names stay: `EF_GATE`, `EFX_SONG`, `efx_song`,
`song_place`, `seq_song_six`, `EFX_NGATE`, `GT_LV`, `GT_PAT`, `efx_gate_levels`, `JET_TYPE`, `JET_IN`, `jet_tap`.
Ours: `seq_song_inc`, `efx_song_inc`, `efx_song_set`, `efx_song_wrap`, `EFX_SONG_INC0`, `phaser_mode`, `efx_ph_style`,
`efx_ph_sync`, `mem_class`, `efx_extra_name`, `efx_extra_top`, `ins_own_extras`, `mst_own_x`, `jet_run`.

**Adaptations.**

- The place is read at every stretch, not once a block, and each row call gets its own first frame's place; the
  look-ahead captures it in its `LA_CUT` events instead of rewinding; no snap to `step_tick - 1` and no -1 under a clock
  in; the divisor is `six_cur`. The gate's and jet's rate is the feed's increment, not `efx_bpm`. The feed boots at
  120 BPM's increment.
- The gate is a residual row; its levels are bytes over `z[8..11]`, and a pattern byte of 24 or more is named "all",
  as it plays.
- Jet and deep are a residual row on the phaser's one block; the mode is the style plus 3 × SYNC, so a SYNC turn fades
  a block as a style turn does; the pool keeps jet ↔ deep's run and re-asks between the allpass and jet. The phase is
  in `quiet`, no `tag`. The taps' centres, swing and loop gain ramp across a call (upstream's
  clicked on a knob turn); at rest the loop is upstream's. SYNC clamped at 4 at the dispatch. The exp2s are upstream's
  precise ones with `lint_qm` waivers.
- A send's X2 and X3 are its FX track's `TP_I2X2` and `TP_I2X3`. STYLE and SYNC take no lock and no MOD lane on a
  track, a kit, a send or Master FX, and a step plays the hand's byte for them; upstream's master takes lanes there.
- The gate's credit is upstream's line; its source was not found, and `LICENSING.md` says so.

**Verification.** `make test` 403, `make test-base` 126, `make check` clean, `dsp_hash` 1,038 cases, 0 differ (8 new).
`efx_ins_match`: the gate, jet, deep and jet sync bit-exact under our feed (jet at rest; its turns within 2.5 dBFS).
The look-ahead on and off give the same place bits and the same mix up to a tempo change; the gate's step 1 rises at a
mid-block count-in downbeat. Budgets from the parent: image 617,900 → 625,812 B before the rebase (626,324 B on
`454c244b`), free SRAM −8 B, CPU1 stack 1,988 of 2,560 B. Unit 1: over plain, the gate +0.95 on T4 and +4.47 on Master
FX (under the chorus's +1.52 and +6.35), jet +2.56 and deep +2.53 on T4, Master jet +9.71 (over, clean, shipped on the
owner's word); C2's same-sound forms took jet to +2.38 and Master jet to +8.53. Jet in RAM code not kept (0.16 / 0.48
points a KB).

**Not ported.** `1f4220d1`'s delay rare code and `fx_test` overrun (no such tests or smear here). `11ef00c0` changes
nothing here: `efx_ins.c` builds at -O2. Upstream's jet draws no new picture, and neither does ours.

## The size work's first pass: the outliner, the COLD lists and the kits' table (2026-12-18)

**Source.** LOOM's parked size commits ([81](../reson8/81-loom-v037-programme.md) "Parked: the size work"), started
on the owner's word (2026-12-18) with `main`'s image at 627,724 B of the 630,716 B slot: `4b22f80b` (the machine
outliner over the o2 units' COLD code and the unity build's main loop), `adc13b32` (`ram_place` clones shared
helpers), `084f6c7e` (header inlines kept once by `linkonce_odr`), `59bfb7cb` (more non-per-sample functions COLD),
`779eb444` (the factory kits' table packed), `01134fce` (help cards by BPE), `89e0e8e6` and `3811feec` (`pages.c`
dedups). Branch `size-work` off `main` `50206a0d`.

**Path mapping.** Upstream's `build.sh` → `tools/build.sh`; `tools/size_fns.py`, `tools/gen_kits.py` the same;
upstream's `app/ui.c` `kit_factory` → `app/project.c` `kit_factory_sound`; `base/tools/build.py` (ours: the native
arm and `open_tool`).

| Step | Upstream | Image, bytes | What moved |
|---|---|---:|---|
| `4e3b6639` | `4b22f80b` | 627,724 → 627,036 (−688) | o2 COLD functions outlined (−408): seq.c 117 callers, hybrid.c 19, synth.c 13, drumline.c 12, fx.c 5, pattern.c 5; the unity main loop outside `SIZE_FILES` (−280) |
| `4f602739` | `adc13b32` | → 626,836 (−200) | `hyb_restrike` 1,356 → 1,096 B, `smp_one` out of line beside it |
| `f71517e4` | `59bfb7cb` | → 626,292 (−544) | `master_filter_db` −366, `master_filter_hz` −214, `note_to_deg` −50, `voice_steal` −38, the `menv_*` |
| `da6767fa` | `779eb444` | → 626,024 (−268) | `GKIT` 1,430 → 1,119 B + `GKIT_AT` 20 B, `kit_factory_sound` +28 |

**Adaptations.**

- The outliner's flag goes to every unit made from the IR pass (`FM1B_OPEN_PASS_CFLAGS`, `*.pass.ll`), not
  upstream's `FM1B_OPEN_CFLAGS`: `bt_sbc.c` (its RAM filterbank) and the loader do not go through the pass and stay
  unoutlined. `ram_place`'s alwaysinline groups are numbered past the kept groups (they collided with the new
  `nooutline` ones: `master_tail1` called `glide1` across the XIP line) and are `nooutline` too.
- In the unity build `ROOTS` adds upstream's `plat_cpu2_run`, `plat_cpu2_wait`, `plat_cycles` and our `boot_upkr`
  (upstream's `boot_lzma`/`boot_image`); `KEEP_WHOLE` keeps libc's `mem*` (the audio path's `llvm.memcpy`/`memset`,
  which `reachable()` does not follow) and the flash driver (`fl_*`, `fls_*`) unoutlined.
- `ram_place` clones only a helper whose flash callers are all COLD; one a hot flash function calls (`fm_flush` in
  `do_delay`, `slot_mix` in `render_pieces`, `v_sounding` in `voice_chunk`) stays always inlined everywhere, so no hot
  flash body changed.
- `59bfb7cb`'s names are mostly absent here; ours are its kind (once a note, a change, the UI). The ones that run once
  a block (`mf_plan`, `mf_coefs`, `master_filters_block`, `efx_meets`, `seq_advance`, `seq_until_event`,
  `seq_keys_live`) stay hot: as COLD they measured −436 B more (625,588 B), with `mod_update`, `clk_tick` and
  `retime_tempo` then out of line under hot callers.
- `gen_kits.py` reads every key back from the packed bytes and refuses a header that does not give the same 13 bytes.

**Verification.** Every caller of an outlined run in each object is a function without `nooutline` (checked on the
objects' relocations against each `.pass.ll`'s attributes). RAM code 39,552 B, free SRAM 13,224 B, main stack 8,384 B,
interrupt stack 4,932 B and CPU1 2,016 B unchanged at every step. The kits: all 10 × 11 keys × 13 bytes decode as the
old table's. `make test` 409; the base tests `os-units`, `ramcode`, `llvm-disassembly`, `build-stale`, `stack_depth`,
`cpu2-stack`, `bta-jobs-flags`; `dsp_hash` 1,038 cases, 0 differ. No unit run: the A/B is the owner's, on the
per-block COLD code now calling outlined runs (seq.c's `keys_play`, `punch_update`, `players_follow_par`,
`brain_follow_par`, `resync`, `bend_tick`; synth.c's `synth_prepare`, `glfo_prepare`, `me_prepare`, `mod_publish`;
hybrid.c's `hyb_motion`, once a chunk on a held voice).

**Not ported.**

- `084f6c7e`: measured +200 B (the unity's copies lose the inliner's bonus for a last call to a local function, and
  most copies here differ in their build, which keeps them apart); with the o2 units alone +52 B. `--icf=safe`
  already keeps one copy of identical code.
- `3811feec`: already here as `list_named` (`fe5bec84`, 78 rows).
- `89e0e8e6` (218+/280− lines of `pages.c`): left for the `pages.c` rewrite with PR #82, as `pages.c` is changing on
  other branches. `01134fce` was taken in the second pass, below.

### Second pass: the big face in the region, the cards packed (2026-12-18)

| Step | Upstream | Image, bytes | What moved |
|---|---|---:|---|
| `1dcee13f` | `4dbbc8f1` | 626,024 → 619,648 (−6,376) | `LFONT_L`'s 6,514 B of glyphs to run B; free SRAM +16, main stack 8,388 B |
| `4d8cc465` | `01134fce` | → 618,324 (−1,324) | the cards' 3,280 B of text to 1,560 + 256 B; free SRAM 13,016 B (−224: the three unpack buffers) |

- **The big face.** A content change inside the existing region, not a map change. Upstream's `LFL1` section of
  `gen_res.py` is here the instruments' directory's last entry, family `HBS_FAM_FONT` (4), identity 0, its bytes after
  the frames wavetables in run B (`gen_instruments.py --font`, the file `gen_font.py` writes beside `loom_font.h`). The
  package carries run B as before (type 102, written by the update loader after the app); the payload's CRC binds it
  to the build. Run A 72,864 → 72,888 B (18 of 19 sectors), run B 36,864 → 43,380 B (11 of 18). A build without the
  family never asks for it, and the set finders never answer it. While the region lacks it `FONT_L` is the 23 px face
  (`gfx_loom.c` `lt_l`): upstream enlarges the 15 px bold face, for which our `loom_text` has no scaling path. Checks:
  `instr_test`'s font cases, `gen_instruments_test`'s `FontEntry`, `flash_map_test` (run B rebuilt with the build's
  glyphs, one font entry), scenario `res_bigface` (there, `res 0` missing, `res 1` there again), the layout sweep with
  and without the region (no audit findings either way).
- **The cards.** The rows stay in `pages.c` inside `#if 0 /* CARD rows`; `tools/gen_cards.py` reads them (upstream's
  generator owns the strings) and checks every string decodes back; the host's `cards_audit` holds `card_s` to the
  rows' own text.
- Screens: every scenario's screenshots and outputs against `d225a2cf`, 646 of 648 the same; the two others are
  `res_missing` (the 23 px fallback, as meant) and the debug page's host-timed peak load.
- **Not taken: the factory presets in the region.** Every reader runs on the main loop (`ui.c`, `project.c`,
  `samples.c`'s SysEx, `pages.c`, `synth.c`'s `preset_first`), none on the audio path or in an interrupt, but about
  25 sites read `PRESETS[k]` directly (half in `ui.c`, changing on other branches), five host DSP tests take the array
  itself, and a missing region would leave a new project's band and PRESETS without sounds. The two steps above closed
  the gap without it.

## 64 user presets, preset packs and PROJECTS' rows (landing 4 of 90, 2026-12-18)

**Source.** LOOM `b471084` (64 user presets, 32 an object in the pool), `3257221` (USER_PUT, `user_preset_from`,
`tools/loom_presets.py`, the host's `trkname`/`userdump`/`sysexfile`), `910bb38` (`level_fit`), `b7a147e` (the tools up
to U64), `481c9e7` (the projects as rows, each with its tempo and scenes), `4a71af8` (`RSV_SCENES`, read with the
slot) and `2ea25a2`'s words; upstream's current form read at `9f5b9e36`. Design:
2026-12-18-user-presets-projects-design. Branch
`l90-4-presets` off `main` `8df95da4`.

**Path mapping.** `project.c`'s `user_preset_get`, `user_preset_set`, `user_preset_from`, `user_preset_put`, `up_load`,
`up_image`, `presets_load`, `presets_image`, `project_slot_info` → `app/project.c` under the same names; `app.h`'s
`OBJ_UP0`/`OBJ_UP1`, `NUSER_PRESETS`, `UP_PER`, `UP_LEN`, `user_name`/`user_engine`, `RSV_SCENES` → `app/app.h`;
`samples.c`'s USER_PUT → `app/samples.c`; `ui.c`'s `preset_apply`, `save_user_preset`, `act_save_preset`, `act_project`
→ `app/ui.c`; `pages.c`'s `proj_summary`, `list_projects` → `app/pages.c`; `tools/loom_presets.py` → the same path.

**Adapted** (the design's seams): the objects are this tree's containers (`RSPR`, a `PRES` section, unknown sections
carried); `user_preset_t` is this tree's (74 B) with upstream's `hpf`, `me`, `s1k3` and `s1x` fields and our `s1mode` (Insert 1's six, landing 3's: `userpreset_insert1.xy`), `PRLC`/`PRME` retired; RAM also
keeps `user_inst` (PRESETS' h1 instrument); no converter for the presets object's old 16 (owner); USER_PUT is command 32
and `PRESETS_FORMAT` is 1; the PROJECTS rows are on HOME's list too and the open slot's row reloads it; the tempo and
scene count are found through the container's table. `OBJ_BLE` moves 58 → 60 as upstream's did. Backup version 4.

**Not taken.** `juno_import.py` (`b8972fb`) and `prophet_import.py` (`2486ee3`, `e0ff77d`), and their hunks in
`3257221`, `910bb38` and `b7a147e`: they map onto knit, which this tree does not have. Upstream's boot move of the old
16 presets and its version-1 backup load (no converter while private). The web presets page and its USER_GET/KIT_PUT
commands (`abc9e898`, later, not in this landing).

**Verification.** `make test` (427), `make check`, `dsp_hash` 1,051 / 0 differ. `userpresets64.xy`, `presetpack.xy`,
`glo_projects.xy`; `sections_test.py` (both objects), `store_migrate_test.py` (the frozen stores' U1 no longer read,
their dump re-read from them), `identity_test.sh`, `old_reader_test.sh`, `store8_test` (with both objects: eight songs of
five sectors still fit, full slots four), `install_contract_test.py`, `loom_dump_test.py`, `userpreset_insert1.xy`. Image 624,776 → 626,296 B
(+1,520) on `8df95da4`; merged with landings 3 and 5 and Insert 1's six kept, `main` `b94538d6`'s 626,540 → 628,144 B
(+1,604; 2,572 B of the slot free), SRAM free 12,224 → 12,352 B. Not on a unit yet.

## `fdfddc0`'s kit half and `7c5bb50`, a kit's sends through its own dynamic filter (landing 5 of 90, 2026-12-18)

**Source.** LOOM `fdfddc0`'s `app/dsp/drumline.c` hunks (`dynf_run(f, l, r, s1, s2, m)`, `lo[8]`, `hi[8]`) and its
manual paragraph, and the addendum `7c5bb50` (a kit's sends through its filters; its inserts stay before its sends).
Set aside at landing 5 of 69 (Q8, "its own decision"); the owner wants it (2026-12-18, [90](../reson8/90-loom-v038-programme.md)
decision 3). Design: the spec. Branch `l90-5-kitdynf`
off `main` `8df95da4`.

**Path mapping.** The same file, `app/dsp/drumline.c`; `drumline_bus` (ours: the shared kit's bus on the parts' sum)
takes the sends, and `app/engine.c`'s two shared-kit call sites (`kit_post2` on the second core, `render_sub` after
the wait) pass `ts1` / `ts2`, which `kit_join` has already summed there. `docs/MANUAL.md`: upstream's paragraph in
this manual's words.

**Adaptations.**

- Upstream's arithmetic, in this tree's shape: the pair's fused two-channel loops kept (`dynf_lo2`, `dynf_hi2`,
  `dynf_gain2`, each called for the pair and then the sends), where upstream loops four mono channels; the compressor's
  `qm_exp2` / `qm_log2` as before (upstream's `fm_exp2f` / `fm_log2f`).
- **The sends' gate** (ours): the sends' pair is skipped in a sub-block whose send words are all `+0` and whose running
  cuts' states are exactly 0, read as bits (`dynf_sends_idle`). It gives the filter's own result bit for bit.
- `DRUMLINE_BYTES` 2,240 → 2,264 (the struct +32 B into its 8 B of slack); the kits are in `.spare`.

**Verification.** `dsp_hash` 1,051 → 1,057: the 20 `drum <model> 4` cases moved (the filter on, every key sending;
upstream's 30 `drum * 4`), six `drum sends dynf` cases new (`none`, no key sending, the parent's hash), the rest
identical. `drumline_test`: send 1 through a 2 kHz low cut -35.21 dB, as the pair's; no key sending, the sends `+0`
every word; the gate against the ungated filter, bit for bit over 6 s (4,063 sub-blocks skipped); `split_render`
with the sends through the bus. Host instructions a sample, eight voices: off 596; on, every key sending, 690 → 773;
on, no key sending, 627 → 631. Image 624,776 → 625,136 B; free SRAM 12,712 B unchanged. The unit's figure:
[90](../reson8/90-loom-v038-programme.md) row 5.

**Not ported.** `94af3196`'s later dedup of the per-block set-up (our drumline's shape differs).



## `543e088`'s slot 1, `cb4b5740` and `893e17b6`: Insert 1 holds any effect, its ring-out, the LFO on every insert knob (landing 3 of 90, 2026-12-18)

Branch `l90-3-insert1`; the design. Not in `main` yet.

| Upstream | Here | Adaptation |
|---|---|---|
| `543e088` (slot 1: `TP_S1K3`, `TP_S1X1..X4`; `list_slot`'s whole `EFX_ORDER` on `P_CHARACTER`) | `app/dsp/synth.h` (`TP_S1MODE`, `TP_S1K3`, `TP_S1X1..X4`, `tp_lock2_at`, `slot1_defaults`), `app/dsp/synth.c` (`ins_tell`, `INS1_ID`), `app/pages.c` (`slot_offers`, `slot_id`, `slot_ef`) | the six appended after the drums' filter envelopes, not before the mod envelopes (every stored index stays); a mode byte as Insert 2's `TP_I2MODE` (upstream keeps a slot's reverb type in an extra); no converter; a preset, user preset or kit lays the six at the effect's defaults (upstream's format 17 keeps them in a user preset: landing 4) |
| (`2ab9df7`, read for the tail) | `app/dsp/synth.c` (`ins1_tails`, the tail loop, `kit_ring`) | rebuilt: Insert 1 rings out by Insert 2's rule when it holds an effect past the character's seven; upstream runs both slots on every tail and rings while a character's states are above 1e-5 (option B there, not taken: the fold's bias keeps a delay behind it awake here) |
| `cb4b5740` (`lfo_ext`'s `LD_AMP` table, `lparam_amp`) | `app/dsp/synth.c` (`lfo_ext`, `lparam_amp`, `lfo_ins_knob`, `busmv`, `char_prep`) | the table and names as upstream's; the per-block read rebuilt (upstream's knobs took the offset each block already): the bus re-tells both inserts only while the LFO's destination is an insert knob, no voice overlay for them |
| `893e17b6` (the names in `.bss`) | as upstream's | none |

**Verification.** `dsp_hash` 1,051 identical, 10 new (`insert1 delay tail`, `insert1 reverb tail`, `insert1 chorus`,
`insert1 phaser jet`, `insert1 delay insert2 lofi`, `kit i1 delay`, `lfo ins1 tone fold`, `lfo ins1 tone ring`,
`lfo ins2 k3 delay`, `lfo ins1 k3 delay`); `synth_test`'s Insert 1 tail and kit hold checks (each failed with the tail
rule at 0); `engine_slot_test`'s Insert 1 effect claim; `store_migrate_test`'s `s1_case` (a round trip, the stride
before the six); scenarios `insert1_any.xy` and `lfoinsert.xy` (upstream's, our ids). No unit run yet.

## PR #82, the UI size pass and DSP dedups (2026-12-18)

**Source.** Upstream LOOM PR #82, the eight size commits after the v0.38 round: `c5c2a3b2` (the unified BPE+LZ string
pool and cards), `52db72d2` (table-driven lists/settings/actions), `d52f5e35` (page names and knob bindings),
`9615860d` (compact 4-arg draw/text/format primitives), `1af89ec1` (shared renderers and split draw frames), `a67b418a`
(input/LED/reader folds and global-free wrappers), `94af3196` (909 and drumline dedups; the 909 does not exist here)
and `54cb5157` (FX control maths and reverb/delay loops). Branch `pr82-size` off `main` `888ef57f`; worktree
`.claude/worktrees/pr82-size`. Design: the spec. Merged into `main` (`1248a799`, 2026-12-18).

| Step | Upstream | Image, bytes | What moved |
|---|---|---:|---|
| `fc47af9a` | `94af3196` (drumline half) | 628,144 -> 627,628 (-516) | `x_post` shares the x-models' shaper/DC/gain loop; `key_post` split (neutral fast path inline); `x_blep_pair` out of line **left** (+1,032 B but `x hat` 232 -> 266 instructions a sample on the drumline bench) |
| `067d7b28` | `54cb5157` (the parts that map) | -> 627,216 (-412) | reverb tone setup dedup; `spu_tick_m`'s comb/IIR/APF loops; `spu_derive` COLD; `spu_decimate` hoist. Left: delay smear-allpass fold and plate comb lag fold (+17/+23 a sample on `efx_bench`) and phaser `ap_coef` fold (+3.5 plate / +2.3 delay a sample); control maths was already `qmath.h` wrappers here; no `d909.c` |
| `615a963d` | `c5c2a3b2` | -> 622,880 (-4,336) | unified 128-token BPE + LZ + suffix pool in `tools/gen_cards.py` (cards + `ACTIONS`/`ABOUT` + `S_*` strings; `card_unpack` replaces the three static buffers, SRAM +64 B); `bpe_*`, `say_*b`, `sp_cat_b`, `list_*b`/`row_name`; migrated `ACTION_NAME`/`ABOUT`/`DONE`/`UNDOABLE`, `say`/`sp_cat`/list/draw literals and `midi_cc_name`. Left: one pool tier (one build configuration). The component-name tables (`COMP_NAME`/`RAMP_VAL`/`BEND_VAL`/`TON_VAL`/`JUMP_MOVE` -> `*_OFF`) and the platform strings in `app.c`/`bt.c` (`usb_host_poll`'s table, `bt_adev_text`/`bt_dev_text`; `host.c` already consistent) landed 2026-12-19: image 622,112 -> 621,944 B (-168), SRAM, RAM code and stacks unchanged |
| `445f998e` | `9615860d` | -> 622,136 (-744) | `ui_r`, `ui_fr`, `ui_t`, `ui_tb`, `ui_tf`, `ui_col`, `ui_font`, `FSPEC`/`HRC`/`HFR`; `gfx_loom.c` `lt_f[4]`; static-font/colour draw/text calls converted. Left: dynamic-font/colour writer calls, `s_cat2`/`s_num`/`hash_bytes` |
| `c852e8e8` | `52db72d2` (parts) | -> 621,660 (-476) | `pick_sets` 5x32 bitmask, `ask_num`, static list buffers to locals (section-head buffers kept static; `list_named`/`list_actions`/`list_projects` were already here), plus a nested `bpe_cat` pass from `c5c2a3b2`. Left: `list_change_do`/`action_run` dispatch tables and `list_sound`/`list_slot` buffer reuse (our extra landings 3/4/5, MOD, meter, audition diverge). The remaining mapped `52db72d2` parts landed 2026-12-19 after `ffaa9323`: `BIT_SET`/`list_bit_sets` (with the missing setting words in the cold pool), the `UPICK` wrap/clamp pickers, `action_run`'s early `pick_sets` check, `list_sound`'s static values and `list_paste_sound`/`list_slot_row`/`list_menv`/`list_settings`/`list_steps`/`list_build` temporaries to locals, and `pat_copy_lanes` shared by pasting and COPY TO EMPTY; image 621,944 → 621,936 B (−8), free SRAM 12,560 → 12,776 B (+216), RAM code 39,528 B and stacks unchanged, `make test` 437, `make check` clean, scenarios/text equal. Still left: the diverged `list_change_do`/`action_run` dispatch rewrite and per-block action helpers (our extra actions), `list_act` table (here `list_named`/`list_actions`) |
| `6c5889fa` | `a67b418a` (wrappers) | -> 621,264 (-396) | `pst`/`pstw`/`lfind`/`lalloc`/`lclear`/`mval`/`mlpg`/`mlpgw` and their call sites. Left: input/LED/reader dispatch folds and `noinline` stack allocators |

**Adaptations.** `tools/gen_cards.py` keeps our `#if 0 /* CARD rows` source of truth and host `cards_audit`; the
generator emits `ACTION_NAME_OFF`/`ABOUT_OFF`, suppresses the cards in the host audit to their rows' text, and decodes
every chunk through `bpe_next` on the way out. `FT_L` maps our region-fallback `lt_l` (not upstream's `LFONT_L`).
`1af89ec1` is **left**: our draw renderers diverged (landing 3/5/6, Euclid, Strum, MOD, no large type), so its
merges would be a rewrite. `d52f5e35` landed adapted 2026-12-19: `page_name_of`'s `{engine, page, name}` override table
(our drum/midi entries), `grp_pages` as the single source of `group_n`/`grp_page` (our page enum, extra pages and engine
set; `P_KITF`, `P_INSERT2`, `P_MOD` and `DEBUG_BUILD` membership kept), the drum key's `tp_page_param` table,
`bar_knob`'s shared clamp, `mod_step_nudge`, `aux_engine_knobs`' table, the `page_footer` direct-string table and
`kv_bar`/`kv0`/`kname_raw` (with `kv0` at the bar-less call sites). `k_pat`/`pat_cued` were already here (rated-320).
Left: `ktp_page` (our `page_knobs` already has one `tp_page_param` loop) and the diverged `knob_do` page switch (our
`PAGES` table already dispatches each page's own knob). Image 621,936 → 621,528 B (−408), free SRAM 12,776 B, RAM code
39,528 B and stacks unchanged; `make test` 437, `make check` clean (the `lane_steps` rule's reviewed `kv` entry follows
it to `kv_bar`), screens/text equal. `x_blep_pair`, the plate/smear folds and the phaser setup fold are left for
measured hot-loop cost. `x_sqfix` keeps `x_blep` inline.

**Verification.** Every step `dsp_hash` 1,067 cases, 0 differ. `make test` 430, `make check` clean, `make build`
final image **621,264 B** of the 630,716 B slot (was 628,144 B on `main` `888ef57f`: **-6,880 B**), RAM code 39,528 B
unchanged, free SRAM 12,352 -> 12,560 B (+208), main stack 8,392 -> 8,600 B (+208: decode buffers), interrupt stack
5,216 -> 5,224 B (+8), CPU1 2,244 -> 2,252 B (+8). No `base/` change, so no `make test-base`. Scenarios: all
screenshots and text outputs equal `main`'s baseline (0 diffs after rerunning the timing-flaky shot; the `host:`
timing line ignored; the debug build's peak readout is host-timed); `layout_sweep` clean. Unit 1 A/B (2026-12-18): A `36D671AA` / B `CF3606FD`, `aud all` long_exp 73.77→73.62, shallows 60.28→60.37, rainysunday 81.68→78.68, all clean; store restored and `main-CF3606FD` installed, unit 1 runs `CF3606FD`.

**Unit A/B must check** the per-block code that moved: the drumline x models' `x_post` (out of line, once a chunk; host
bench `x hat` 232 vs main 240 a sample), `spu_derive` (now COLD/minsize, once a 16-frame chunk while an SPU reverb
runs), and `spu_tick_m`'s folded loops while a reverb size glides; the UI wrappers/decoders are main-loop only.
**Unit 1 (F508), 2026-12-18** (A `main` `36D671AA`, B `pr82-size` `CF3606FD`; `load_probe --song` 60 s, one run a
build, `unit_guard` on, BT to the A2+; `reson8/build/pr82-unit/`): `aud all` A / B: long_exp 73.77 / 73.62 (drum 1.26
/ 1.23: x kick/snare/hat), shallows 60.28 / 60.37 (fxj 23.65 / 23.43: SPU hall), rainysunday 81.68 / 78.68 (synth0
45.66 / 42.58, layout); every run guard 0, drops 0, heals 0, trips 0, store unchanged. Start store restored byte for
byte, `main-36D671AA` reinstalled; unit 1 runs `36D671AA`.

## `d9c9ca4b`, the delay at half rate throughout (2026-12-19)

**Source.** LOOM `d9c9ca4b` ("The delay runs at half rate throughout: #91's cleaner sound at less cost", issue 96), on
`1b7661f0`'s "#91" delay (here landing 2 of [90](../reson8/90-loom-v038-programme.md), merge `971f74c1`). Upstream's
host count 173 → 151 instructions a sample; on a unit a heavy project 98.9 % load with 107 dropouts → 92.7 % with none.
Branch `delay-half-rate` off `main` `d0e34c69`.

**Path mapping.** Upstream's `app/dsp/efx.c` `dl_run` (both its plain and full instances), `dl_reset`, `dl_even`,
`dl_interp`, `SAP_*`, `do_delay`'s rest test → `app/dsp/fx.c` `delay_plain`, `delay_extras`, `delay_sleep`,
`fx_states`, `dl_time`, `dl_interp`, `SAP_*`; the tone's corner (`dl_run`'s per-block `tq`/`kb`/`ka`) → `fx_derive`'s
`dl_tone`; upstream's `efx.h` `efx_delay_t` fields → `fx.c`'s `dlx_t` (in the slot's union room); `fx_test.c`'s tone
comment → `tests/host/fx_test.c`.

**Adaptations.**

- Upstream's algorithm in both of this tree's loops (the plain one and the extras' WOBBLE/SMEAR one), with the lag
  and no-lag sends sharing it: the send to 22.05 kHz through HB15 (our doubled ring of 16 kept); a slot read once,
  then the tone, the 40 Hz high-pass (`DL_HK` 0.0114 a slot), smear and the feedback; the read back to 44.1 kHz through
  HB15's other phase (`dl_interp`, lush's `lu_interp` shape); the send written `DL_EARLY` (14) frames plus the lag into
  the line's past; the time's chase 0.0016 a slot, at most twice `DL_WARP`; smear's allpasses 190/64/200/68 slots and
  the send's wait 261. The 10 kHz two-pole return (`dl_lp`, `dl_lp_t`) and `DL_HB_LATE` are gone.
- **The tone's number** (seam: `fx_derive`): `pt[3]` holds the bilinear one-pole's `k / (1 + k)`, `k = qm_tan_pi(fc /
  22050)` with the corner held at upstream's `tan 1.5` (10.5 kHz; `qm_tan_pi` gives 14.10 there), and the loop takes
  the other number as `1 - 2 kb`. Upstream glides the full-rate coefficient and maps it with `tan`/`log` each block the
  knob moves; here the glide is on `kb` itself (the same corner at rest, a slightly different path while the knob
  turns, no transcendental in the block).
- **The time's bound** (seam: `dl_time`): the even count of frames is also held at twice the run's length. A slot's
  run cut to its time holds the floor of half the time in slots; the rounding up can pass it by one, where the read
  would be the newest slot. Upstream's line has room past the time.
- **`FX_SMEAR_ROOM`** stays 1,566 int16 (the pool's asks for a SMEAR delay unchanged); the half-length allpasses and
  wait use 783 of it. Halving it would give back 1,566 B of pool per SMEAR delay and move those projects' layouts; not
  done here.
- **Optimisation round** (bit-identical, `dsp_hash` 0 differ at each step): the extras' loop built for speed, not size
  (`ead5a7a4`; it was `minsize` while landing 1 was over the app slot); smear's two allpasses a side in one out-of-line
  call (`f44b7cab`); the read-back rings interleaved L/R, both sides' interpolation in one call (`8a956965`); one int16
  a side while the time sits on a slot (`92331556`: `tap16`'s blend is `a + (c - a) 0`, `a` to the bit). Tried and not
  taken: walking the frames a pair at a time (plain flat, extras +4.7), the send's decimation skipped over a silent
  window (+8.5 under input, −8.4 in a tail), the pointers hoisted (extras +4), `sap_run` inline (SMEAR −54 but WOBBLE
  +8), the extras' loop specialised by smear (+2,492 B).

**Verification.** `dsp_hash` 1,067 cases: 13 moved by design, the cases that run a delay into their window --
`insert delay tail`, `insert1 delay tail`, `insert1 delay insert2 lofi`, `lfo ins2 k3 delay`, `lfo ins1 k3 delay`,
`set-up moved`, `fx delay 0/1/2`, `fx delay lag`, `master fx delay wobble 96`, `master fx delay smear 96`, `master fx
delay wobble smear 64 width 40` -- re-based; the other 1,054 identical. `kit i1 delay` runs the delay but its first echo
falls past its window (a probe adding 0.001 to the delay's output moves it). `fx_test`'s tone check: 0.0918 → 0.5940
(6.5x; 3.25x before, upstream's 6.5x). Host instructions a sample (`tests/host/efx_bench.sh`, a track's slot, stereo):

| Row | `main` | the port | after the round |
|---|---:|---:|---:|
| delay (plain) | 228.6 | 183.6 | 162.8 |
| delay, WOBBLE 64 | 352.9 | 265.6 | 214.3 |
| delay, SMEAR 64 | 602.9 | 389.1 | 322.9 |
| delay, both | 624.0 | 401.7 | 334.9 |
| a send's delay, lag 0 (`fx_process_lag`) | 188.6 | 143.4 | 122.6 |
| a send's delay, lag 256 | 219.5 | 143.6 | 122.7 |

At tone 127, repeats 0 (one echo): a 7.05 kHz tone's image at 15 kHz 28.1 → 39.1 dB under its echo, the echo itself
−4.19 → −0.19 dB (the old read's loss up top); a 15 kHz tone's alias at 7.05 kHz 39.2 dB under the echo's level at
7.05 kHz, as before. `make test` 431, `make check` clean. Image 621,264 → 621,644 B (+380: the port −24, the round
+404); free SRAM 12,560 B, RAM code 39,528 B and the main stack 8,600 B unchanged; interrupt stack 5,224 → 5,220 B,
CPU1 2,252 → 2,248 B. No device install; not on a unit yet.

**Fixed: the time's chase lands on its target.** Once `|target − dcur|` was under about 0.3 frames the chase's step
rounded away (tempo 120 → 117: `dcur` stayed at 11,307.70 against 11,308), so after any change the read sat 0.15 of a
slot between two for good, the repeats losing some top each pass (about −3 dB at 10 kHz, −0.7 at 4 kHz) and the one-read
path never taken. Upstream's chase is the same. `dl_chase` snaps `dcur` onto the target under half a frame, at all three
chase sites (both loops' per-slot step and `delay_sleep`'s per-block one); the same probe now lands on 11,308 and reads
on a slot (`dl_on_slot` 5,654). `dsp_hash`: 2 cases moved and re-based, `master fx delay smear 96` and `master fx delay
wobble smear 64 width 40` (SMEAR glides the time 522 frames sooner to its end in the window), the other 1,065
identical. Host instructions a sample: SMEAR 322.9 → 301.9, both 334.9 → 325.5, plain 162.8 and WOBBLE 214.3 → 213.9
(unchanged within noise). Image 621,644 → 621,736 B (+92); SRAM, RAM code and stacks unchanged.

**Unit A/B must check** the delay's load against `main` on a project with a delay on a send and on an insert (plain),
and one with WOBBLE and SMEAR: the sends' job `fxj` and the track inserts' share should fall (the delay's loop runs a
slot per pair of frames, one read a side at rest); and by ear the repeats on time and brighter at bright tone
settings (the old read lost about 5 dB at 8 kHz a pass), SMEAR's first repeat still on the beat, a time turn gliding
without zips.

**Unit 1, 2026-12-19** (A `CF3606FD`; B `0F85F8BD`, this round merged into `upstream-sounds`, whose three presets commits add factory presets and no audio code; `load_probe --song` 60 s, one run a
build, `unit_guard` on, BT to the A2+; `reson8/build/delay-unit/`): `aud all` A / B long_exp 73.43 / 74.01, long_exp
with WOBBLE 64, SMEAR 64 on FX I and a delay on T3's Insert 2 (slot 2, scratch) 78.16 / 75.14, last_train 67.85 /
67.04; the sends' job `fxj` 29.30 / 27.83, 37.29 / 29.80, 31.38 / 29.13. long_exp's +0.58 is `synth0`, `drum` and
`wait` (layout); the delay's own job fell on every song. Every run guard 0, drops 0, heals 0, trips 0, store unchanged.
No listening round: the A/B left no doubt on load, and the brighter repeats are the change's purpose.

## 31d79e0, the DSP rooms to their structs (2026-12-19)

**Source.** LOOM `31d79e0` ("the DSP's rooms to their structs' sizes on the FM-1"), the mapped parts only. This tree's
device structs measured (`-fdump-record-layouts`, 32-bit pointers): `synth_t` 22,920 B (host 22,992), `master_t`
1,132 B (host 1,136), `drumline_t` 2,256 B (host 2,264). Rooms: `SYNTH_BYTES` 22,952 → 22,924 (4 B device margin;
host 23,024 kept), `MASTER_BYTES` 1,792 → 1,136 (4 B device margin; the host's exact 1,136), `DRUMLINE_BYTES`
2,264 → 2,260 device and 2,264 → 2,268 host. `FXSLOT_BYTES` stays 5,760: no device allocation uses it now (the
slots are `EFX_SLOT_BYTES` 216 in the pool, `fx_slot_mem`/`mst_slot_mem`), and `fx.c`/`efx.c`'s static asserts tie it
to `FX_STATE_BYTES` and the chorus line; upstream's 1,744 has no consumer here.

**`.spare`.** `synth.c`'s UI/first-core knob and name caches moved `.bss` → `.spare` (NOINIT, outside the SRAM budget):
`eknob` 384, `lparam` 12, `lpname` 32, `dk_ring` 192, `mid_names` 36, `mid_p` 12, `amp_nm` 84, `amp_names` 36,
`amp_p` 12, plus `tp_info_par`'s two `ring[2]`/`at` pairs 50 B — 850 B raw (`dk_at`, `eknob_ready` stay in `.bss`).
None is touched by the voice render or the second core (UI, `synth_prepare`, note start and `menv_target_ok` on the
first core only), and `.spare` is accessible to both cores anyway (`dl_line` already lives there).

**Verification.** `make build`: image 621,528 → 621,556 B (+28, layout/constant; no DSP code change), free SRAM
12,776 → 14,296 B (+1,520: `.data+.bss` 103,932 → 102,444 B (−1,488), `.pool` 332,976 → 332,944 B (−32)), RAM code
39,528 B, main stack 8,600 B, interrupt stack 5,220 B and CPU1 stack 2,248 B unchanged. `.spare` 12,932 → 13,772 B
(+840: the 850 B moved less the 3 kits × 4 B from `DRUMLINE_BYTES`, plus 2 B padding), leaving 76 B of NOINIT's
13,848 B past `.noinit`. `make test` 437 passed, `dsp_hash` 1,067 cases 0 differ, `make check` clean. Host prints:
`synth_t: 22992 of 23024`, `master_t 1136 of 1136`, `drumline_t 2264 of 2268`. No device run (no behaviour, stored
format or audio change); not flashed.
