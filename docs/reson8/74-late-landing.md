<!-- SPDX-License-Identifier: MPL-2.0 -->
# 74 — Late Landing

**Status: score written and rendered on the host, 2026-12-08; carry in `main` since 2026-12-09, the song in slot 8 on
unit 1 (the workspace memo), heard there.** A 32-bar song for carry, the
fifth voice mode of the chord moves design and its
plan, written on the carry branch as `tools/demos/late_landing.py`
(songkit), which writes `tools/demos/late_landing.xy`. A companion to [record 73](73-chord-moves-song.md). The calls
made and what the score changed from the plan below are in §8; §1–§7 are the plan it was written from.

**Revised 2026-12-08 against the carry design.** The first draft used the Play 3 page (MOVE, CURVE, TIMING, TIME),
named moves such as Bloom, curves such as `smooth` and `scale steps`, and the conductor re-pitching held notes; none
of them will be built, so the song is rewritten with carry, the portamento, the glide trick and step lengths only.

## 1. The hook

At 96 BPM, play Am–F–C–G, two bars per chord. A beat is 625 ms, a sixteenth 156 ms and a bar 2.5 s. The bass states
the new root on beat 1. The pad does not move with it: for one beat it holds the old chord over the new root, then
slides into the new chord and has landed by beat 3. The landing is late by design, and the beat it waits makes each
change a suspension that resolves:

| Change | Beat 1: old chord over the new root | Beats 2–3: the slide |
|---|---|---|
| Am → F | A–E–C over F, a major seventh | E rises a semitone to F |
| F → C | A–F–C over C, a 6/4 suspension | A falls a tone to G, F a semitone to E |
| C → G | G–E–C over G, the cadential 6/4 | E falls a tone to D, C a semitone to B |
| G → Am | G–D–B over A, a suspended eleventh | all three voices rise, G–A, D–E, B–C |

Two changes resolve downwards (F → C and C → G) and two rise (Am → F and the turn back to Am), so the loop leaves
upwards, sinks through its middle and lifts again. The top voice holds C for six bars, falls to B and returns to C.

Carry is what makes this a slide and not a re-strike. The pad is attacked once, in bar 1, and every chord after it
moves the same three voices. The two exact things in the hook are written times: the bass on beat 1 and the pad's
step on beat 2. The landing between beats 2 and 3 is the portamento's pace (§3), not an arrival time.

T1 is a dry kit: kick on 1 and 3, clap on 2 and 4, a soft eighth hat. The clap on 2 is where the pad lets go and the
kick on 3 is where it has landed. T2 plays short roots (A1, F1, C2, G1) on its own written rhythm, poly, portamento 0.
T5 is the pad: a high, sustained preset, voice mode carry, three voices between G3 and E5 (E3 in bar 1). T6 is a
standalone mono acid answer between A2 and E3, below the pad and above the bass. No track follows the conductor (§3).

## 2. The arrangement

- **Intro, bars 1–8.** The pad alone. Bar 1 opens on bare octaves, E3 E4 E5, and on beat 2 they close in to Am:
  E3 rises a fourth to A3, E4 stays and E5 falls a third to C5. The changes then drift: each takes about a bar to
  settle.
- **Verse, bars 9–16.** The root bass and the dry kit enter. The pad plays the hook at portamento 40 (τ 200 ms),
  settled by beat 3. Keep beat 2 of each chord's first bar free of bass and acid notes, so only the clap marks the
  departure.
- **Break, bars 17–24.** The kit drops. The bass plays one long root a chord, on its first downbeat. The acid answer
  enters. At bar 21 the pad opens upwards into a wide C, and at bar 23 all three voices fall a fourth together into
  G. Both moves are slower and still moving on beat 3.
- **Return, bars 25–32.** The beat comes back with the acid. The pad plays the verse's phrase with a quicker slide
  (portamento 28, τ 98 ms), landed by the and of 2. When the song loops, the last G folds into the intro's octave Es,
  and Am closes in from them again.

## 3. How to score it

**The pad (T5).** Voice mode carry (the Play page's KNOB 1), portamento 40 (KNOB 2), track scale 4 so a step is a
beat, and a 32-step pattern a section. Steps are counted from 1 here (record 73 counts from 0). The chords sit on
steps 2, 10, 18 and 26, on beat 2 of each chord's first bar.
Each is stretched to 8¼ steps, a quarter step past the next chord, because a chord carries only if it is still held
when the next one fires; a step of exactly 8 steps, or the hold trick, would re-attack. The last G's off falls a
quarter step after the next section's step 2, so each section's first Am carries the previous section's G.

The notes go in each step's slots from low to high. Carry pairs each new note, in slot order, with the nearest held
voice, so the order decides the paths:

| Chord | Slots | Pairs from the chord before it |
|---|---|---|
| E octaves (bar 1, step 1) | E3 E4 E5 | from the return's G, at the loop: G3→E3, D4→E4, B4→E5 |
| Am | A3 E4 C5 | from G: G3→A3, D4→E4, B4→C5; in bar 1, from the octaves: E3→A3, E4 stays, E5→C5 |
| F | A3 F4 C5 | A3 and C5 stay, E4→F4 |
| C | G3 E4 C5 | A3→G3, F4→E4, C5 stays |
| G | G3 D4 B4 | G3 stays, E4→D4, C5→B4 |
| C, wide (bar 21) | C4 G4 E5 | from F: A3→C4, F4→G4, C5→E5 |
| G after the wide C (bar 23) | G3 D4 B4 | C4→G3, G4→D4, E5→B4, all down a fourth |

No pairing is a tie, and every change starts from a settled chord, so the pairs are the ones shown.

**The pace.** The portamento's glide is an exponential approach with τ = portamento²/8 ms, so a voice is 63 % of the
way after τ and within 5 % after about 3τ. The glide trick sets one step's τ to 10–80 % of a step, which on the pad's
one-beat step is 62–500 ms. Measured from the pad's step on beat 2:

| Where | Setting | τ | Beat 3 (625 ms) | Later |
|---|---|---|---|---|
| Bar 1, E octaves to Am | portamento lock 100 | 1,250 ms | 39 % | 78 % at bar 2's downbeat, 92 % at its beat 3 |
| Intro, F, C, G | portamento lock 80 | 800 ms | 54 % | 90 % at the next downbeat |
| Verse; break bars 17 and 19 | portamento 40, the knob | 200 ms | 96 % | 79 % already at the and of 2 |
| Bars 21 and 23 | glide trick 80 % | 500 ms | 71 % | 92 % at beat 4, 98 % at the next downbeat |
| Return | portamento lock 28 | 98 ms | 99.8 % | 96 % at the and of 2 |
| The loop: G into E (intro step 1) | portamento 40, the knob | 200 ms | — | 96 % by beat 2, when Am leaves |

In the verse a semitone is 4 cents short at beat 3 and a tone 9 cents, which is landed. The intro's and bar 21's
moves are still audibly moving at beat 3; there the slide is the point, and the kit is not there to measure it
against.

**The intro.** Step 1 holds E3 E4 E5, stretched to 1¼ steps, with no lock: the knob's 40. On the first play they
attack from silence, and that attack is also where the pad's LFO starts its phase: a carried note does not restart
it. When the song loops, they carry the return's G instead: G3 falls a minor third, D4 rises a tone and B4 rises a
fourth, so the chord folds into octaves within the beat. Step 2's Am, with its lock of 100, then closes in from them
over the first two bars. Three different notes, not one note three times: three identical notes would start in the
same frame with the same oscillator state and sound as one voice at three times the level, and the step editor on
the unit removes a note that is already on the step, so such a step could not be entered or edited by hand.

**The bass (T2)** stays plain: short roots, portamento 0, no carry. In the verse and the return it plays the root on
beat 1 of each bar, and in the second bar of a chord again on the and of 3. Nothing on beat 2.

**The acid (T6)** needs nothing new. Voice mode legato, portamento 0, track scale 1 (sixteenths). It plays in the gaps
after the pad has landed: beats 3 and 4 of a chord's first bar and the second bar's first half, silent on each chord's
beats 1 and 2. A slide is a step stretched to 1¼ steps followed by a step with the glide trick at 30 %, which on a
sixteenth is τ 47 ms, 96 % there by the next sixteenth. A rest before a note gives a fresh attack. The portamento stays
at 0 because in legato every note would glide with it, the fresh attacks too.

**No conductor.** The pad's notes and slot order are written, not followed. Follow would resolve them against the
chord and could change the pairings above. The progression is fixed, so writing it costs nothing.

**No mode lock.** No change in this song wants a fresh attack. Where one is wanted, a step length of exactly the
distance to the next chord re-attacks with the old chord's natural release. A lock to poly on a stretched step would
attack over the old chord until its off.

## 4. What it needs from the feature

Task numbers are those of the carry plan.

| It uses | From |
|---|---|
| Carry: a held chord's voices taken by the next chord, nearest pitch first, in slot order, with no attack | Task 1 |
| A carried voice gliding from where it sounds, with the portamento or the step's glide trick | Task 1 |
| A first chord, with no voices held, attacking at its own pitch, not sliding in from the last note | Task 1 |
| One chord id per step firing, so a step's three notes carry as one chord | Task 2 |
| A carried note leaving the track's LFO running (only an attack retriggers it) | the spec |
| Carry on the Play page's KNOB 1, and the tie rule as the manual states it | Task 3 |
| A project with a carry track saving and loading | Task 4 |
| The portamento and its locks, the glide trick, step lengths, mono legato (the acid) | today's firmware |

## 5. Limits this song runs into

- **No arrival time.** "Landed by beat 3" is the verse's 96 % at portamento 40, from a departure on beat 2. The
  departure is exact; the landing is the curve's pace. A slide that has to arrive on a beat from the downbeat cannot
  be written; the hook moves the departure instead.
- **Slow is limited.** The glide trick's top on a one-beat step is τ 500 ms. A slower single change takes a portamento
  lock, whose top is τ ≈ 2 s (portamento 127).
- **The pairings depend on the slot order and on the chord before.** A chord entered in another order, or a change
  that arrives mid-glide, pairs differently. The score writes low to high and every change starts settled.
- **One attack for the whole song.** The pad's envelopes stay at sustain from bar 1, so any change of colour has to
  come from the preset (an LFO, a slow filter), not from the notes. On an engine whose sound depends on the note it
  started on (the hybrid's zone stays the attack's), each voice keeps its E's zone wherever it goes: E3's voice
  stays between G3 and C4, E4's between D4 and G4, and E5's between B4 and E5.
- **Section boundaries.** Each section's first Am carries a G from the previous scene's pattern. A scene switch
  leaves the scheduled offs alone, so the G's off still fires a quarter step after the switch. The host render checks
  it first.
- **Loops end held notes.** At the end of a looping change the held notes' offs are cancelled, and a song that ends
  with its loop off stops, which cancels them too. So the G → E fold needs the song's loop on, and a section looped
  on its own on Arrange re-attacks at its loop point. Audition whole songs (`load_probe --song`), not a looped
  section.

## 6. Listening checks

- Bar 1: the E octaves close in to Am, with no re-attack.
- The verse: each chord's beat 1 sounds the suspension in §1, and the pad has landed by the kick on 3. The bass's
  downbeat and the pad's landing are two distinct moments.
- Bar 21 opens upwards into C, still moving on beat 3; bar 23's three voices fall a fourth together.
- The acid slides on its stretched steps and attacks after its rests.
- The return keeps the verse's phrase with a tighter landing, and the loop folds G into the E octaves and closes in
  to Am again.
- The pad never re-attacks after bar 1.

Write the score as `tools/demos/late_landing.py` via `songkit.py`, render its `.xy` on the host and listen through a
full loop. No demo yet uses a track scale other than 1, and songkit counts a Clip's bars as 16 steps each, so at scale
4 one songkit bar is four bars of music. The pad's section is therefore a 2-bar Clip with `.pattern(scale=4)`, whose
sixteenth positions are the pad's beats: 32 steps, eight bars. The kit, bass and acid stay at scale 1 in 8-bar
Clips. Check on the host that the pad's pattern is 32 steps and lines up with the others' eight bars. The loop's fold
into the E octaves and bar 23's parallel fall are the two places to check first. On the unit, the
workspace memo's rules apply.

## 7. Open calls (owner), as they stood before the score

Each is answered in §8; the owner listens on the unit and corrects.


- The title. Late Landing still describes the hook: the pad lands a beat behind the bass on every change. The
  recommendation is to keep it.
- One attack for the whole song, or a fresh attack where the kit drops at bar 17 (the verse's last G at exactly 8
  steps). That option relies on the G's off firing before the break's first step across the scene switch, whose step
  can fire early; it is untested.
- The pad's preset and engine. The one-attack plan favours an engine whose voice does not depend on its start note.
- The return's portamento 28. It tightens the landing; it may also lose the lean, in which case the return stays at 40.
- Whether the acid plays in the return or stops at bar 24.
- 96 BPM. A faster tempo shortens the beat the pad waits, and the verse's portamento would have to follow.

## 8. The score (2026-12-08)

**Tracks.** T1 the parlour band's Linen kit, dry (kick 1, hat 3, open hat 4, clap 5, rim 8). T2 `pulse bass`, poly,
portamento 0, its octave offset set to neutral so written roots sound where they are written. T5 `wide pad` (pulse:
three detuned oscillators), carry, portamento 40, low cut 28, a 32-step pattern at track scale 4 a section. T6
`squelch` (pulse, ladder filter), legato, portamento 0. FX I a dark quarter echo, FX II a hall. No groove and no
nudges anywhere, so every note's end is where its length puts it (a swung track's lengths stay on the nominal steps).
The song's loop is on.

**The calls.**

- **Title: Late Landing, kept.** It names the hook: on every change the pad lands a beat after the bass.
- **One attack for the whole song.** The re-strike at bar 17 would rest on an untested scene-switch timing, and the kit
  dropping out already marks the break; one attack is the song's premise. (The timing has been tested since: a step
  written to end on the switch ends before the next scene's first step, `seq_test` `t_carry_held_across`, and on a
  carry track that step strikes, `t_carry_swing`.)
- **The pad: `wide pad`.** A pulse-engine pad, whose sound does not depend on the note it started on (the hybrid's zone
  problem in §5 does not arise), and three detuned oscillators keep a held chord alive for 80 seconds with no new
  attack. A filter LFO a chord long was tried for colour (wave, synced 2/1, amount 22) and dropped: on the host it
  closed the pad to under -70 dB around every change, so the preset's own filter envelope is the colour.
- **The return's portamento 28, kept.** The departure stays on beat 2, so the suspension on beat 1 (the lean) is
  untouched; only the slide is quicker, which sits with the full kit and the acid.
- **The acid plays in the return.** The return is the song's fullest section, and the acid is its only line between
  the bass and the pad.
- **96 BPM, kept.** The verse's 200 ms slide fits inside its beat at this tempo, as §3 sets out.

**What the score changed from the plan.**

- **The bass** has a little more than "root on 1, and on the and of 3 in the second bar": in a chord's first bar an
  octave on beat 4 and the root on its and; in the second bar the octave on the and of 4. Beat 2 of every bar stays
  free. The break's long roots are softer (velocity 86) so the break does not outweigh the return.
- **The kit** has a ghost kick on the and of 4 in bars 4 and 8 of a section and a rim pickup into the next section;
  the return adds an open hat on the and of 4 and two rim ghosts a bar.
- **The acid** is one 8-bar phrase, a call per chord within A2–E3, used in the break and the return. Each chord's
  phrase starts on beat 3 of its first bar and ends by beat 3 of its second; the slides are written as §3 says (a
  1¼ step, then the glide trick at 30 %).
- **Levels** from the stems (§9): pad 100, bass 124, acid 114 with its cut at 58, kit 118.

## 9. Host checks (2026-12-08)

- **The pad never re-attacks.** A probe of the score with every other track's notes taken out, read a sixteenth at a
  time from bar 1 to bar 36 (the loop's first four bars included): the synth voices sounding were 3 and the pad's held
  voices 3 at every one of 576 reads. A re-attacked chord would leave its old voices releasing (4 or more). With the
  whole song, the pad's held voices are 3 at every read too, through the three scene switches and the loop. The probe
  was ad hoc at first; since 2026-12-09 it is `tools/demos/late_landing.py --check`, which fails on any read that
  differs (made to strike, a pad step of exactly 8 beats, it reports 96 reads sounding 6).
- **The pairings and the suspensions**, read off the pad's stem by the fundamentals present: bar 9 beat 1 (verse) is
  G3 D4 B4 over the bass's A, and beat 3 is A3 E4 C5; bars 11, 13 and 15 likewise hold the old chord on beat 1 and the
  new one on beat 3. Bar 21 is F on beat 1 and C4 G4 E5 by beat 4; bar 23 is C4 G4 E5 on beat 1 and G3 D4 B4 by beat 4.
  At the loop, bar 33 is moving on beat 1 and E3 E4 E5 by the and of 1, and Am by bar 34 beat 3.
- **Pattern lengths.** The pad's four patterns are 32 steps at scale 4 (`pat 5 N 32 4`), the kit's, bass's and acid's
  128 steps at scale 1: each eight bars, a paragraph's length.
- **The render** (`tools/demos/render.sh late_landing`): 84.1 s, peak -13.9 dBFS, nothing clipped, -24.8 LUFS, no gaps;
  peak synth voices 5 of 16, model load peak 50 %, mean 30 %. Section RMS of the mix: intro -41.8, verse -35.3, break
  -34.1, return -34.7 dBFS (the host's levels, 6 dB under the codec's scale).

The listening checks in §6 are the owner's, on the unit.
