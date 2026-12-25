<!-- SPDX-License-Identifier: MPL-2.0 -->
# 55 · The pages against upstream's

2026-11-27 · `main` (`1af579c5`) · the programme's landing 1b ([53](53-upstream-capability-programme.md) §"Pages
and UI", plan) · upstream LOOM `9ed457d` (fm1-base
`8b6b43bb`)

## What changed

Upstream's `3574aca` and `541aca7`, in this tree:

- **FX is the track's own**: Insert 1, Sends, Throws (a MIDI track: Throws alone). **FX I and FX II are GLO's**,
  after Mix: GLO is Mix, FX I, FX II, Master EQ, Master FX, Master filter, Master out, LFO, Setup (Debug in a debug build). FX I's
  and FX II's SEL lists are their own; Mix's leaves them out. The buttons light by the group.
- **GLO remembers its page**: from another button it opens the GLO page last visited; on a GLO page, Mix. On Sends,
  the SEL list goes to FX I and FX II. FX still opens Insert 1.
- **Character is Insert 1**: the page, its help card, the header, PRESETS' word, and the LFO and
  amp destinations ("insert 1", as upstream names them).
- **HOME held + a knob**: back to its default on a sound, effect or master page (a track's parameter tp_info's, an
  effect's knob that effect's own, an FX strip's and the master's a new project's). Said, undoable, never a lock.
  Arrange keeps HOME + KNOB 1 as the tempo's tenths.
- **The centre catch**: a centred knob turned through its middle stops there for two detents (400 ms apart at most);
  a turn landing more than 16 past goes there; MIDI lands as sent.

## The page table, both sides

From both simulators' `speakdump` (`tools/upstream_speakdump.sh`: every page as the reader names it, with its place
in its button's group), on a new project. Same name and same place unless a row below says why.

| Button | Upstream `9ed457d` | Ours |
|---|---|---|
| HOME | Arrange, Song | Arrange, Song, **Band** (`P_BAND`, after `P_SONG`: the design) |
| SEQ | Steps, Bar (the MOD track: Lanes) | the same (landing 6, [71](71-mod-track.md): the Lanes row closed; `P_MOD` after `P_STATUS`, the 33rd page, SEQ or EDIT opening it while MOD is picked) |
| EDIT | Engine, then the engine's: Sub / Osc 2 / Mod / Levels, Play, Play 2 | Engine, then the engine's: Sub / Engine 2, Play, Play 2 |
| ENV | Amp env, Filter, Filter env (a kit: the key's three, Kit filter) | the same |
| FX | Insert 1, **Insert 2**, Sends, Throws (a kit: the same four, landing 8) | Insert 1, Insert 2, Sends, Throws; a kit's the same four ([66](66-kit-slots.md)) |
| LFO | LFO, LFO 2 | the same |
| ARP | Players, Players 2, Hold, Weave | the same |
| GLO | Mix, FX I, FX II, Master EQ, **Master FX**, **Master filter**, Master out, LFO, Setup, Debug | the same (landing 5a, [69](69-master-fx.md): the Master color row closed, the page is upstream's Master FX; landing 5b: the Master filter row closed, `P_MFILT` between Master FX and Master out, GLP 10, nine pages in a release build and ten with Debug; no tradeoff was taken, so no row of ours) |

## Where we differ, and why

| Upstream | Ours | Why, and what ends it |
|---|---|---|
| Osc 2, Mod, Levels | — | knit's, rayon's, tartan's pages: engines not here (sound engines are ours to choose) |
| — | Sub 4/4, Engine 2 | frames', h1's and the hybrid's second pages; a kit key's and a MIDI track's Engine 2 — ours |
| an effect's "return" knob, the reverb's tone read bipolar | the effects' four knobs, tone 0..100 | The effects list (landing 4) brings the slot layout and its value text |
| The lock editor walks a lock of Insert 2's effect (`TP_I2EF`) in its catalog's order (its ids are its order) | in id order; the slot's list and PRESETS walk upstream's order (`EF_ORDER`) | Landing 4 appended its six ids (13..18) rather than renumber; the lock editor turns through ids ([68](68-residual-catalog-rows.md) §8) |
| juno at mix 0: the dry × `mix_up(0)` (0.99999785) | the dry exactly | The runner's fades end at mix 0 and must end on the dry (landing 4, [68](68-residual-catalog-rows.md) §8). Beside it, upstream's juno can read one past its line (`ln[1024]`) at a rounding edge; ours reads `ln[0]` |
| EDIT from Mix with FX I or FX II selected returns to the last instrument | EDIT from Mix with FX I or II selected opens its page 2 (LOW CUT, HIGH CUT, TO FX II, a delay's WIDTH) | Ours (landing 7a, [65](65-ergonomic-band.md)): upstream cannot reach the page either. Ends when upstream reaches the page |
| Mix's muted kick key: the kick-only feed (rumble on a kit) still hears the kick; upstream's tap ignores the mute | the feed takes the key's fade too: a kick muted at the mixer is muted wherever it is heard | Ours on purpose (landing 7b, [65](65-ergonomic-band.md) §7b.3): a mute is the sound's. `mixmute_test` has the case |
| A kit muted at the mixer: its level zeroed after its slots, so Insert 1 and Insert 2's tails stop | all its keys muted before its slots, so the inserts ring out as a synth track's Insert 2 does; `g` stays the punch's and the host's | Ours ("make kit match synth"; landing 7b, [65](65-ergonomic-band.md) §7b.3) |
| Mix's card line 2: "Turn SELECT for FX I, FX II, the master and Setup." beside the kit-key sentence; the hint "BLACK mute\|SEL+BLACK wet only\|hold to solo\|WHITE play"; the card's "SEL for projects" | "Kit key held: white mutes sounds. SELECT: FX, master, Setup."; the hint without "\|WHITE play" | The card must name every place in two lines, and SEL on Mix opens the track's list here, not the projects. The wording is for the owner's eye (landing 7b, [65](65-ergonomic-band.md) §7b.3) |
| Help cards: undo on HOME + REC, redo on HOME + PLAY | undo on HOME + OCT−, redo on HOME + OCT+ | Ours on purpose (`70556adb`, 2026-10-26: left and right for back and forward, moved rather than added) |
| HOME + PLAY is redo; PLAY SONG in Arrange’s SEL list starts the song, switching to the Song page to do it | HOME + PLAY starts the song from its start on any page, and a press mid-song starts it again from its slot’s step 1 | Ours: the song without leaving the page — `70556adb` moved our redo to HOME + OCT+; upstream keeps its own |
| HOME on Arrange opens the Song page | HOME opens the one of Arrange, Song and Band last used, and on any of the three Arrange; SELECT turns between them | Ours: HOME remembers its page as every page button does, so EDIT and back stays on Band, and a second press is the first page: HOME twice is the anchor |
| — | Band, HOME's third page: the eight tracks' sounds, PRESETS through every engine's sounds of a part, one undo for a browse, KEEP | Ours: no page of upstream's shows who plays. PRESETS on EDIT's pages stays in the track's own engine, as upstream's |
| OCT on every page with a keyboard: the keyboard's octave | on Band the track's (`TP_OCT`, a synth track's alone), SEQ + OCT the keyboard's | Ours: the octave is part of choosing a track's sound, and its pattern has to move with the keys |
| RANDOMIZE T2 TO T8 gives each track a sound of its part in a new band, a kit or MIDI track too | each track's own sound's role (of a sound with two, the one it was picked under on Band), the part only where the sound has none or its role has one preset; kept, kit and MIDI tracks left alone | Ours: Band keeps tracks, and the row is one action from all three of HOME's pages |
| Help cards and SAVE's message: 3 slots, "LOOM-8" | 8 slots, "RESON-8" | Ours: eight project slots, the product's name |
| FX's help card: PRESETS the next effect, SEL every effect | PRESETS the type, SEL its knobs | Until the catalog (landing 4) Insert 1 has types, not effects |
| The lock editor, the p-lock latch, the Debug page's rows, the reader's audit words | ours | Features of this tree, not divergence |

## The slot page's rows (landing 4)

2026-12-02 ([68](68-residual-catalog-rows.md)): **tremolo, autowah, univibe, juno, rat and rumble join the catalog on
upstream's slot page**, with upstream's words, kinds (`EK_SYNC` printed as the LFO's speed, `EK_LIST` as juno's I, II,
I+II, a turn held to 0..2), `ABOUT` lines and list order (off, drive, rat, fold, crush, ring, tilt, tape, sampler, lofi,
tremolo, phaser, univibe, chorus, juno, autowah, delay, rumble, reverb, under their groups). **Every row's picture is
upstream's** (`origin/main:app/pages.c` `draw_slot`'s branches in `draw_slot_pg`), the five older rows' (chorus,
phaser, lofi, delay, reverb) included; the delay's picture repeats at this tree's feedback (`0.95 ×` its repeats
knob), not upstream's `fx_delay_fb`. `slot_pic_test` holds all eleven. The two known differences are the table's rows
above: the lock editor's walk of `TP_I2EF` in id order, and juno at mix 0 the dry exactly.

## The audit's numbers

`speakdump` lines, upstream / ours / the same text: screens 172 / 150 / 100, help cards 24 / 21 / 13, messages
270 / 270 / 269, knob texts 265 / 245 / 197, list rows 488 / 389 / 164. The screens' and cards' differences are the rows
above. The knob and list-row differences come from the engines and effects each tree has (upstream's catalog, knit,
rayon, MOD; our h1, frames, hybrid sets), plus Mix's mutes, so they all fall into the later-landing and ours-on-purpose
rows. No generic string on a page this landing touched still differs, except where a row above says why.

## Commands

    tools/upstream_speakdump.sh            # upstream 9ed457d's simulator from the local clones, both dumps
    sh tests/run_tests.sh                  # pages.xy, reset.xy, catch.xy, insert1_say.xy and the walkers
