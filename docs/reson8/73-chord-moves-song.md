<!-- SPDX-License-Identifier: MPL-2.0 -->
# 73 — slackwater: the chord moves song

**Status: score written and rendered on the host (2026-12-08); carry in `main` since 2026-12-09, the song in slot 7
on unit 1 (the workspace memo), heard there.** A song for carry, the fifth voice
mode of the chord moves design, written on its
plan's code: `tools/demos/slackwater.py`, its `slackwater.xy`. What the
score changed from the design below, and the open calls made, are in §7. A companion to [Late
Landing](74-late-landing.md).

**Revised 2026-12-08 against the carry design.** The first version was written against the design's first draft: the
Play 3 page (MOVE, CURVE, TIMING, TIME), named moves, curves and the conductor re-pitching held notes. None of them
will be built, so this version uses carry, the portamento, the glide trick and step lengths only, and its hook, a
landing timed to beat 3, is replaced by one those can play.

## 1. What the song is

A tide in two parts: a pad that drifts, glides, sags and falls, and a stab riff that bends. The hook is **the bend**.
A stab chord on the "and" of beat 4 is held over the bar line, and the next bar's chord takes its voices instead of
striking: the notes the two chords share stay, the others slide into the new chord. Beat 1 belongs to the kick, and
the chord arrives on it by bending, with no attack.

The bend suits the glide that exists. An exponential approach is fastest at its start, so its moment is the
departure, which the step puts exactly on the downbeat; the arrival is soft and nothing in the song waits for it.

The verse bends twice a phrase, at its end (Dm up into Em, Em up into Am). The chorus bends into every bar: F, G and
Am each rise a tone, then the whole chord falls a fourth into Em. Its last bar is the slack water: the kit stops and
the pad sags toward Em so slowly that the return pulls it back before it gets there. The return bends into every bar
and the pad bends with the stabs.

## 2. The song

84 BPM, A minor, 32 bars. A beat is 714 ms, a bar 2.86 s, a sixteenth 179 ms. The progression is `i – VI – iv – v`
(Am, F, Dm, Em) in the intro, verse and return, `VI – VII – i – v` (F, G, Am, Em) in the chorus and `i – VI – iv – i`
in the outro, a chord a bar.

| section | bars | pad (T5) | stabs (T3) | with them |
|---|---|---|---|---|
| intro | 1–8 | carried, drifting (127) | bar 8's pickup: the first bend | — |
| verse | 9–16 | carried, landed by beat 3 (54) | the riff; bends into 12, 13, 16, 17 | kit, bass |
| chorus | 17–23 | struck each bar | a bend into every bar | kit, bass, acid, percussion |
| (slack) | 24 | sags from Am toward Em | silent to the pickup | the bass's held E |
| return | 25–28 | bends with the stabs (27) | a bend into every bar | kit, bass, acid, percussion |
| outro | 29–32 | drifting (127); bar 32 falls an octave | — | — |

The pad's figures in brackets are its portamento. The intro's first chord attacks; in the intro, verse, return and
outro no change after it does, and in the intro and outro none arrives. Bar 24 is the chorus's last bar: the kit and
stabs stop, and the return's first bend pulls the pad back before it reaches Em.

Tracks: T1 kit (kick on 1 and 3, clap on 2 and 4, a soft eighth hat), T2 bass (mono, portamento 0, roots on beat 1
and the "and" of 3), **T3 the stabs** (carry, sustaining, between D4 and E5), **T5 the pad** (carry, sustained,
between G3 and F4 under the stabs, falling to A2–E3 in bar 32), **T6 the acid** (mono legato, between A2 and E3), T8
percussion in the chorus and return. Every note is written. No track follows the conductor (below).

### The bend (T3)

Steps here are counted from 0 (the panel and Late Landing count from 1). The riff stabs the "and" of every beat
(sixteenth steps 2, 6, 10 and 14 at track scale 1; the panel's 3, 7, 11 and 15), half a step long. The step length
makes the stab: T3's preset needs an amp envelope that sustains (high sustain, short release), because a carried voice
keeps the pickup's envelope, and a decaying stab would be near silent by the downbeat it bends into. A bend is three
settings on two steps:

- **The pickup**, the "and" of 4, stretched to 2¼ steps, so it is still held when the next bar's step 0 fires; step
  15 stays empty. A full-length stab would release first and the downbeat would strike.
- **The downbeat**, step 0 of the next bar: the new chord, with the glide trick at 50 %. On a sixteenth that is a time
  constant τ of 89 ms: 86 % of the way by the next sixteenth, 95 % at 268 ms. It is 6 steps long, so it rings to the
  "and" of 2, whose stab strikes (an off at exactly the next step comes first). A bar entered by a bend leaves out the
  riff's "and" of 1.
- **T3's portamento stays at 0**, so the only glides are the bends'. A carry track's attacks start at their own pitch.

The carried voices keep the pickup's level and velocity, so the pickup is written at the accent the bend wants. Carry
pairs each new note, in slot order, with the nearest sounding voice, so the slot order decides the paths: shared
notes first, then a rising chord's other notes top-down and a falling one's bottom-up. Each table below is written so
that every note's partner is the nearest by at least a semitone; none relies on a tie.

| into bars | change | written, in slot order | what moves |
|---|---|---|---|
| 9, 13, 25 | Em → Am | E4 G4 B4 → E4 C5 A4 | E stays; G up a tone, B up a semitone |
| 12, 16 | Dm → Em | D4 F4 A4 → B4 G4 E4 | all three up a tone |
| 17, 21 | Em → F | E4 G4 B4 → C5 A4 F4 | up a semitone, a tone, a semitone |
| 18, 22 | F → G | F4 A4 C5 → D5 B4 G4 | all three up a tone |
| 19, 23 | G → Am | G4 B4 D5 → E5 C5 A4 | up a tone, a semitone, a tone |
| 20 | Am → Em | A4 C5 E5 → E4 G4 B4 | all three down a fourth: the chorus's one fall |
| 26 | Am → F | E4 A4 C5 → A4 C5 F4 | E up a semitone; A and C stay |
| 27 | F → Dm | F4 A4 C5 → F4 A4 D5 | C up a tone; F and A stay |
| 28 | Dm → Em | F4 A4 D5 → E5 B4 G4 | all three up a tone |

The closest call is the fall into bar 20, where E4's partner A4 is 5 semitones away and the next, C5, 8. The struck
stabs between bends use the voicing their bar was entered with.

### The pad (T5)

Track scale 16, so a step is a bar. Voice mode carry, portamento 54 on the knob. A carried change is a step
stretched to 1¼ steps followed by the next bar's chord; a struck one follows a step of exactly one step. So bars
1–15 are stretched, bar 16 is exactly one step (bar 17, the chorus, strikes), bars 17–22 are one step each, bars 23
and 24 are stretched (24 and 25 carry), bars 25–31 are stretched and bar 32 is one step. Slots, shared notes first:

| chord | slots | from the chord before (verse order) |
|---|---|---|
| Am | E4 C4 A3 | from Em: E4 stays, B3 → C4, G3 → A3 |
| F | A3 C4 F4 | A3 and C4 stay, E4 → F4 |
| Dm | A3 F4 D4 | A3 and F4 stay, C4 → D4 |
| Em | G3 B3 E4 | bottom-up: A3 → G3, D4 → B3, F4 → E4: down while the stabs go up |
| G (chorus) | G3 B3 D4 | struck |

The pace of each section, measured from the change (τ = portamento²/8 ms; the glide trick's τ is its share of the
step, here a bar):

| bars | setting | τ | by beat 2 | by beat 3 | by the next change |
|---|---|---|---|---|---|
| 1–8 | a portamento lock of 127 on each step | 2,016 ms | 30 % | 51 % | 76 % |
| 9–16 | portamento 54, the knob | 365 ms | 86 % | 98 % | settled |
| 17–23 | steps of one step: each chord strikes | — | — | — | — |
| 24 | bar 23 stretched; bar 24 with the glide trick at 80 % | 2,285 ms | 27 % | 46 % | 71 % |
| 25–28 | a portamento lock of 27 on each step | 91 ms | 86 % by the next sixteenth | settled | settled |
| 29–31 | a portamento lock of 127 on each step | 2,016 ms | 30 % | 51 % | 76 % |
| 32 | an octave down, the glide trick at 80 %, length one step | 2,285 ms | 27 % | 46 % | 71 %, then off |

- **The intro and the outro drift.** Each change starts before the last one has arrived: a voice moving a tone is
  about half a semitone short when the next change takes it. With no bass or kit to measure it against, that is a
  drone that moves without settling.
- **The verse lands.** At beat 3 a tone is 4 cents short, which is landed.
- **Bar 24 is the slack.** Am over the bass's E sinks toward Em, a 6/4 resolving in slow motion: A3 toward G3, C4
  toward B3, E4 held. At bar 25 it is still 71 % of the way, about 0.6 and 0.3 of a semitone above G3 and B3, and the
  return's Am carries it back up within a sixteenth. The tide turns before it arrives.
- **The return bends with the stabs**: τ 91 ms against the stabs' 89 ms.
- **The outro falls.** Bar 31's Dm (A3 D4 F4) carries into Am an octave below (A2 C3 E3), each voice falling about an
  octave: 71 %, nine semitones or so, when the step ends at the loop point and the pad releases. The intro's first
  chord then attacks, as it does on the first play.

### The acid (T6)

Nothing new: voice mode legato, portamento 0, sixteenths, answering the stabs in the gaps. A slide is a step stretched
to 1¼ steps followed by a step with the glide trick: 70 % in the chorus (τ 125 ms, 76 % there by the next sixteenth,
loose) and 50 % in the return (τ 89 ms). A tie without the trick changes pitch at once, and a rest before a note gives
a fresh attack at its own pitch. The portamento stays at 0 because in legato every note would glide with it, the
attacks after a rest too.

### Not used

- **The conductor.** The pad and stabs are written. Harmony snaps each note to the nearest chord tone and can put two
  voices on one pitch (A3 and C4 both to B3 on Em), which would carry two voices onto one note and change the
  pairings above. The progression is fixed, so writing it costs nothing.
- **A mode lock.** The chorus pad's re-strikes are steps of exactly one step, which release the old chord as the new
  one attacks. A poly lock on a stretched step would attack over the old chord until its off. No change here wants
  that.

## 3. What it needs from the feature

Task numbers are those of the carry plan.

| it uses | from |
|---|---|
| Carry on T3 and T5: a held chord's voices taken by the next chord, nearest first, with no attack | Task 1 |
| A carried voice keeping its level and velocity (the bend's accent is the pickup's) | Task 1 |
| A carried voice gliding from where it sounds, mid-glide too (the intro, bar 25) | Task 1 |
| A carried voice taking the step's glide trick (the bends, bars 24 and 32) or a portamento lock | Task 1 |
| Attacks on a carry track at their own pitch (the riff's struck stabs, the chorus pad) | Task 1 |
| One chord id per step firing, so a step's three notes carry as one chord | Task 2 |
| The tie rule: a stretched step carries; a step of exactly one step strikes | Task 2, Task 3's scenario |
| Carry on the Play page's KNOB 1, and the tie rule as the manual states it | Task 3 |
| A project with carry tracks saving and loading | Task 4 |
| The portamento and its locks, the glide trick, step lengths, mono legato (the acid) | today's firmware |

Nothing from the design's "Later": no held note is moved by the conductor.

## 4. Limits this song runs into

- **No arrival time.** The bends' downbeats are exact; their arrivals are the curve's pace (95 % after 3τ). A chord
  that has to arrive on a set beat cannot be written, which is why the hook is a departure.
- **Slow is limited.** The portamento's top is τ 2,016 ms (127), and the glide trick reaches 2,285 ms only because the
  pad's step is a bar. The intro's drift and bar 24's sag are as slow as anything gets; at 84 BPM neither settles
  within a bar, which is what they are for. A slower tempo would let them settle further.
- **The pairings depend on the slot order and on where the voices are.** The tables are written so that each pairing
  is the nearest by at least a semitone, also from the intro's and bar 24's unsettled pitches. A chord entered in
  another order can cross voices: Dm → Em written bottom-up would send F4 down to E4, A4 down to G4 and D4 up a
  sixth to B4.
- **The bend's level is the pickup's.** The downbeat's velocity is not used; it belongs to the next attack. The
  pickup's envelope carries on too, so on a stab preset that decays the bend is barely heard: T3 needs a sustaining
  amp envelope, with the step length doing the stab.
- **The pad has one envelope per section.** Its colour over a carried stretch comes from the preset. A regular LFO
  keeps its phase through a carry (only a note that attacks restarts it), so a slow LFO on the filter can move under
  the whole intro.
- **Engines.** On the hybrid a carried voice keeps the zone of its attack, so a stab fallen a fourth or the outro's
  pad fallen an octave plays from the wrong zone. T3 and T5 go on another engine, or the first render decides by ear.
- **Section boundaries.** The bends into bars 9, 17 and 25 and the pad's carries into bars 9, 25 and 29 cross a scene
  change. A scene switch leaves the off ledger alone (`track_reset`, `app/seq/seq.c:2315-2347`), so the earlier
  pattern's notes are still held when the new step fires. The reverse case: bar 16's pad, exactly one step long, has
  to release before bar 17's step fires, and a switched track's first step can fire early (`seq.c:2349-2354`). Both
  are checked: `seq_test` `t_carry_held_across` and `t_carry_swing`, and `slackwater.py --check` (§7).
- **Loops end held notes.** A change looped on Arrange cancels the pending offs at its end (`seq.c:4655-4659`), so a
  looped section re-attacks at its loop point and a bend or carry across it is lost; a song that ends with its loop
  off stops and cancels them too (`seq.c:4542`). Bar 32 releases by its own off as written, but carrying it into bar 1
  (§6) needs the song's loop on. Auditions play whole songs (`load_probe --song`), not a section looped on Arrange.
- **The arp and the strum do not carry**, so there is no arpeggiated section.

## 5. How it is written and checked

- The score: `tools/demos/slackwater.py` via `songkit.py`, rendered to `.xy`, then `tools/demos/render.sh` on the host
  and listened to through a full loop before it goes near a unit. songkit writes a pattern as its bars × 16 steps
  (`songkit.py:1248`), whatever the track's scale, so the pad's clip is one bar long: 16 steps, which at scale 16 last
  16 bars. Its section's 8 or 4 bar-steps go at the start, and the scene switch at the section's end cuts the rest.
- To the unit: `tools/song_to_unit.py`, under the workspace memo's rules — back up first, one `SEL` a firmware, restore
  at the end; the unit's firmware read from `FM1-HISTORY.md` before restoring it, not from memory. No install without
  the owner's go.
- First places to listen:
  - bar 9, the first bend: a chord sliding into the kick, or a smear?
  - bar 12, Dm → Em: the stabs rising a tone while the pad falls under them;
  - bar 20, the chorus's fall of a fourth;
  - bar 24, the slack: a turn, or a pad out of tune?
  - bars 25–28: the pad and stabs bending together;
  - bar 32: the fall, its release, and the intro's fresh attack on the loop.
- The load: `measure_load.sh`'s `aud all` means per section. No performance claim from arithmetic; one run's dropout
  count is noise.
- Done means: the score renders, the listening places above are heard on unit 1, the sections' loads are recorded in
  the workspace memo (not here), and the hook is the owner's call.

## 6. Open calls (owner)

- The title, which still fits (bar 24 is slack water), and whether the band is built from the 105 factory presets or
  made for it, with T3 and T5 on which engines. T3's preset has to sustain (§4): a factory stab that decays would
  need its envelope changed.
- The bend's pace: the glide trick at 50 % for the first render; 30 % (τ 53 ms) is a quick scoop, and 80 % (τ 142 ms)
  is lazy, 92 % there at the "and" of 1.
- Bar 24: the sag that never arrives, or a portamento lock of 54 so it lands by beat 3.
- The return: the pad bending with the stabs at 27, or keeping the verse's 54.
- The outro ending on `i` (`i – VI – iv – i`), and whether bar 32's fall releases at the loop point (as written) or is
  stretched so the intro's Am carries it back up.
- How much bending. Bars 17–28 bend into 11 of 12 bars, with the pad bending too in 25–28, under seven pace
  settings across the song, so the feature may crowd the music. One option is to bend into alternate chorus bars
  only (18, 20, 22), striking the rest.
- 84 BPM. Every figure above moves with it: the bends with the sixteenth, the drift and the sag with the bar.
- Neither this song nor Late Landing now uses the conductor, so the design's case of a carry pad following the
  progression has no song. Whether one should is the owner's call.

## 7. The score (2026-12-08)

`tools/demos/slackwater.py` writes `slackwater.xy`: 84 BPM, 32 bars, five scenes (intro 8, verse 8, chorus 8 with the
slack as its last bar, return 4, outro 4), band dusty. Its `--check` renders it with each scene's peaks and then plays
each carry track alone on the host, reading every intended change 30 ms in: the 16 stab bends and the pad's 24
carries hold only the new chord's 3 voices (a strike there would hold 6, the old chord being held past the change;
with T3 and T5 set to poly the same check fails at every one), and the pad's 7 chorus strikes leave the old chord
releasing. The pairings, worked from the voices' pitches with the pad's unsettled glides (intro, bar 24, outro),
are all the nearest by at least 2.3 semitones.

| track | preset (engine) | set to |
|---|---|---|
| T1 | the band's kit (Velvet) | kick 1 and 3, clap 2 and 4, soft eighth hats; conga and shaker in the chorus and return |
| T2 | pulse bass (pulse) | mono, porta 0, octave neutral (written where it sounds): roots on 1 and the "and" of 3 |
| T3 | pulse stab (pulse) | carry, porta 0, sustain 112, release 26, filter sustain 56: the step length is the stab |
| T5 | aurora (h1) | carry, porta 54, release 100: its own slow filter LFO, which a carry never restarts |
| T6 | squelch (pulse) | legato, porta 0, octave neutral, cutoff 58 |

The render (`tools/demos/render.sh slackwater`, `build/demos/out/loom_demo_slackwater.m4a`): peak synth voices 12 of 16,
model load peak 77 %, mean 35 %; the mix -26.7 LUFS, peak -13.9 dBFS, no clipping, no gaps. Stems (RMS dBFS, the
chorus): kit -44.4, bass -40.5, stabs -40.4, pad -45.3, acid -46.6.

**What the score changed from §2:**

- **Bar 16's pad step is one step again (2026-12-09).** The first score had it at 0.9 bar: the composer saw §4's
  untested case go wrong, a step ending exactly at a scene switch still held when the next scene's first step fired,
  so the chorus's first F carried. That did not reproduce at `20ee45c2`: with bar 16 at one bar, `--check` struck bar
  17 (6 voices) before the tie rule landed, as it does after. The rule (the spec's "The tie on a swung track": on a
  carry track a note written to end on or before the next chord's step ends by that step's own start, a switch's
  first step included) now makes bar 17 strike by construction, so the score is back to one step and `--check` passes: 16
  stab bends and 24 pad carries hold 3 voices, the 7 chorus strikes sound 6. With the pending tie (2026-12-09: the
  written end held against the next chord however many steps on) `--check` gives the same.
- **The pad is on h1 (aurora), not the pulse.** With the pad and the stabs both on the pulse, the pulse's voice budget
  took the pad's release tails for the stabs' strikes; on h1 the pad keeps out of it, and aurora's filter LFO is the
  slow movement §4 asks for under the intro. The hybrid is not used (§4's zones).
- **The return's last pickup bends into bar 29**: the outro's first Am (E5 C5 A4) rings 12 steps, so the stabs end on
  a landing rather than stopping. Otherwise the outro has no stabs.
- **The percussion is the kit's conga and shaker** (T1), not a T8 track; a soft shaker comes in at bar 5 of the intro,
  so the first bend has something under it to land on.
- **The bass lifts an octave on the "and" of four** in the chorus and return, and holds E1 through bar 24.
- The acid's figure: sixteenths on steps 0 3-4 7 8 11-12 13 15 (the stabs own 2 6 10 14), the two ties sliding.

**The open calls (§6), made:**

- **Title and band:** slackwater kept (bar 24 is the slack water); band dusty from the factory presets, T3's stab
  changed to sustain (S 112) as §4 requires, T3 on the pulse and T5 on h1 (above).
- **The bend's pace:** 50 % (τ 89 ms). 86 % there by the next sixteenth, so the chord is heard arriving with the
  kick's body; 30 % reads as a re-attack, 80 % smears into the "and" of one.
- **Bar 24:** the sag that never arrives (the glide trick at 80 %). A landed Em would be one more chord; the unfinished
  fall is what the bar is named for.
- **The return:** the pad bends with the stabs at 27. It is what makes the return more than a short chorus.
- **The outro:** ends on `i`, and bar 32's fall releases at the song's end as written (the song does not loop): the
  octave fall is the ending, and a carry back into bar 1 needs the loop on.
- **How much bending:** every chorus bar keeps its bend. The stabs' rising tones F, G, Am are the chorus's melody and
  the fall into Em its answer; striking alternate bars breaks that line. The owner's ear decides on the unit.
- **84 BPM:** kept; the sag and the drift are slow enough only at this tempo or slower.
- **A carry pad following the conductor:** not in this song. The pairings above hold because the chords are written;
  a song for that case is the owner's call.
