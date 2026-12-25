<!-- SPDX-License-Identifier: MPL-2.0 -->
# 91 — A tenor sax for the hybrid: the grain-tail spike, 2026-12-19

**Dropped, 2026-12-23:** the player dropped the tenor sax, and the hybrid's cello has the room and the slot; kept as the record.

**Status: record, 2026-12-19.** Thirteen blind rounds took the hybrid from "a dense bright sustain (a saxophone)" being
out of its reach ([75](75-hybrid-curation-2026-12-09.md) §1) to a tenor sax the owner accepts against its own
recordings, straight and with vibrato, on today's six-zone layout. The winning voice is not the held family's partial
tail: it is a **grain tail** — the recorded attack, then the recording's own cycles overlapped at the note's pitch,
walked forward without repeating. The design that builds it is
the grain tail design. Nothing here touched firmware,
the region or a unit; every render is the spike's numpy model through the device's sample path (22,050 Hz,
pre-emphasis, int16, IMA ADPCM, linear read).

## 1. Source

VCSL (`sgossner/VCSL`, commit `c1ea7bc`, CC0 1.0), `Aerophones/Reed Aerophones/Tenor Saxophone`: `Non-Vibrato`
(sustains at two layers, `vl2` and `vl3`, every whole tone from Ab2 to E6) and `Vibrato` (19 takes). The sparse
checkout is added to the main checkout's git-ignored `build/curation-src/vcsl`. **The names run an octave low**, as the
piano's do: `G#1` sounds Ab2 (MIDI 44), the tenor's lowest note; measured f0s land on their names within 0.02
semitone. `vl3` is the louder layer and the one every round used; the vibrato takes are a softer performance than
`vl3` (measured: 2–20 dB less energy over 2 kHz), so a straight take is only fairly compared with a straight render.

## 2. The rounds

Every page carried one unannounced A = B control; marks are *Different?* and *Keep* (none, A, B, both). Scripts and
pages: `build/sax-round/make.py`, `make2.py` … `make13.py`, pages `index.html`, `r2/` … `r13/` (git-ignored).

| Round | What was heard | Marks | What it settled |
|---|---|---|---|
| 1 | the held family as it is (six zones, `vl3`, 12 partials, vibrato borrowed from the takes): single notes Ab2, D3, F#4, Bb5 against their straight recordings; D3 at 24 partials; vibrato against straight; sax against trumpet; a phrase | every single note kept both; 24 partials lost to the real note (12 kept both); vibrato preferred; sax beside trumpet kept both; **the phrase lost** | the tone fits; the phrase does not |
| 2 | the phrase fixes: a denser set (nine zones), a per-note brightness tilt fitted to each recording | the real phrase won all six rows | colour is not the phrase's problem. Interpolating held levels between zones moved no note over ~1 dB and was not heard: the real sax's colour zigzags note to note (E4 13 dB darker over 2 kHz than its neighbours) |
| 3 | a breath bed: noise shaped from each zone's residual at the raw recording's level (36–40 dB under the tone) | the real one won all four, a held D4 included | a steady bed is not the sax's breath |
| 4 | **grains**: PSOLA from the steady body (8 cycles at 0.6 s, in order); against a modelled texture (partial shimmer and noise pulsed once a period) | grains, a zone per recording: no difference on both phrases; grains, six zones: no difference and both; modelled: lost both | recorded cycles carry the texture; the modelled one does not |
| 5 | long notes (4 s, pools of 8 and 32), vibrato on grains, the upper range | long notes all different with no keep; vibrato lost to the take and was not told from straight; the upper phrase kept both. The owner: "the attack and the body have clear gap or level mismatch" | the attack (the recording sped up) and the body (PSOLA) shift pitch two ways: measured 2–5 dB steps at the handover on transposed notes |
| 6 | one pitch shift for the whole note (the attack's cycles as grains, the pool right after them) | marks unclear; the owner: "too much vibrato" (no vibrato was rendered) | ping-ponging cycles at their own lengths (22 cents end to end) turns the recording's drift into a 12–20 cent wobble at 2.4–10 Hz |
| 7 | the pool flattened (every cycle one length and level), 8 cycles | the real one won four of five (F#4 held kept both) | the wobble is gone; the phrases fell back from round 4 |
| 8 | the recorded attack back, scaled once at note-on to meet the body; six zones against a zone per recording | six zones kept both on phrase 1; the rest lost, a zone per recording included | transposition is not what is left |
| 9 | the pool from the steady body (0.6 s) again; round 4's grains replayed as an anchor | everything lost, the anchors included (phrase 1: no difference → both; phrase 2: both → real). The owner: the body more convincing, the attack/body mismatch revealed | the handover was a one-cycle splice (4–7 ms); and the ear had sharpened over the rounds, so a mark is not comparable across rounds at face value |
| 10 | a 40 and an 80 ms crossfade, its level held by the pair's own correlation | the owner: better, but the real one's "crude texture of its body" (later: and of its attack) | measured: the noise between harmonics was at the real level, but an 8-cycle loop makes it lines (51–69 dB peak over median between harmonics against the real 10–12) — the grit repeated |
| 11 | a random walk (±1 cycle) through 24 cycles, only the slow drift removed; a zone per recording; attack 120 against 250 ms | D3 held: no difference; phrase 1: no difference at both attacks; phrase 2: both at both. **The owner: "i could take this now"** | the voice; 250 ms of attack buys nothing over 120 |
| 12 | round 11 on six zones (14,249 B); vibrato on the walk with a level wobble measured per zone from the takes | phrase 2 and D3 held kept both; phrase 1 lost; vibrato lost to the take and was not told from straight | measured: Bb3 (4 semitones off its root) 10 dB noisier than its recording |
| 13 | the walk replaced by **forward-only jumps**; six against nine zones; vibrato at motion 127 | phrase 1 kept both on six and on nine zones; vibrato at 127 preferred to straight **and to the real take**; 127 and 64 not told apart; the control correct | **accepted**: six zones suffice; the vibrato wants about twice the measured depth |

## 3. What the measurements found

- **The texture** (raw recordings, 1–3 s): the low harmonics' levels wander 0.2–0.3 dB and those over about the 8th
  1–2 dB, at up to ~40 Hz; frequency wander ~0.4 cent; the noise between harmonics 26–40 dB under the tone and
  apparently pulsed once a period (its envelope's line at f0 39–45 dB over its neighbourhood — harmonic leftovers can
  make the same line, so it is suggestive only). The partial tail has none of it, and the steady bed (round 3) and the
  model (round 4) did not stand for it.
- **The overlap-add is exact**: the recording's own cycles overlapped in place come out as noisy as the recording
  itself (D3 −35.5 dB, Bb3 −27.6), so a noisier body is the order's fault, never the windows'.
- **Turning back is the body's roughness.** A walk that reverses, or bounces off its pool's end, overlaps two halves
  from different moments: D3 −27.4 dB against −35.5 real with a ±1 walk; −36.3 with no turn through a pool long enough
  never to reach its end. A turn's chance (0.5 down to 0.05) did not matter; the bounces alone (6–10 a second at 24
  cycles) were enough. Spacing grains by the gap to the cycle walked to made it worse (Bb3 −14.5); whole-sample
  placement too (D3 −25.2).
- **Forward-only jumps fix it**: one cycle in ten, and always at the pool's end, the body jumps to just after one of
  the three cycles most like the current one (correlation of the cycles at 64 points), so the overlapping halves
  match. Own zones: D3 −33.1 (real −35.5), Bb3 −26.2 (−27.6), F#4 −35.1 (−33.5); lines 11.7–12.8 (real 10.2–12.2);
  pitch swing as the real notes'. A jump chance of 0.05–0.2 measured alike.
- **The handover**: the recorded attack, transposed by playback, meets a body whose resonances stay put, so its gain
  differs by transposition (+1 to −7.7 dB measured); a linear fade dipped 1–3 dB where the two partly cancel (D3), an
  equal-power one bumped 2 dB where they agree (F#4); a fade normalised by the pair's own correlation holds the level
  flat on every note measured.
- **Vibrato in the takes**: pitch 26–49 cents at about 4.7 Hz; the level moves 0.5–2.3 dB at the vibrato's rate, at a
  phase on the pitch that changes note to note (−9° to +147°), and more again in slow swells (left out).
- **Sizes**, attack (120 ms) + a 24-cycle pool, IMA: 1,569 B (D6's zone) to 3,810 B (Bb2's); six zones 14,249 B,
  nine 22,218 B; the partial set was 9,504 B.

## 4. What lost, and why (not to be retried as they were)

| Approach | Round | Why it lost |
|---|---|---|
| 12 (or 24) measured partials, held | 1, 2 | single notes pass, phrases do not; no partial count or colour fix reached the phrase |
| interpolated held levels; a per-note tilt | 2 | the instrument's colour zigzags note to note; a tilt matched brightness and still lost |
| a steady noise bed | 3 | a bed is not a reed's breath; it also cost a held note its pass |
| modelled shimmer + noise pulsed once a period | 4 | lost to recorded cycles on both phrases |
| shuffled pools | 4 | a shuffled cycle jumps further than the instrument drifts: 9–17 dB more noise |
| short pools looped (8 cycles), in order or ping-pong | 5–10 | the grit repeats 10–28 times a second: a buzz, not texture |
| ping-pong at the cycles' own lengths | 6 | the recording's drift becomes vibrato |
| the attack sliced into grains | 7 | a tongued onset is not periodic; the phrases fell back |
| a one-cycle splice at the handover | 8, 9 | heard as the attack/body mismatch |
| a ±1 random walk | 11, 12 | every turn back overlaps unlike halves: Bb3 10 dB rough on six zones |

## 5. What is left

- **The breathing** is the owner's remaining tell against the real recordings, consistent over rounds 3–13. It is a
  gap to live with, not a blocker: the owner accepts the voice with it.
- **Legato, dynamics (`vl2`), denser zones, the other held sets**: not tried. Colour that changes note to note may help
  the other held sets too; that is their own work.
- **The device**: the grain tail's CPU a voice; the set's about 16 KB go in the region's run B (about 23 KB free
  there), and it takes a ninth hybrid slot — the design's §8.

## 6. Files

`build/sax-round/make.py` (the partial set and round 1) … `make13.py` (the accepted voice: `make11.py`'s `Walk` with
`MODE` `jump`, `JUMP` 0.1, `TURN`/`HOP` the spike's switches; `make12.py`'s per-zone level wobble), the diagnostics
`diag*.py` and `texture.py`, the pages and their `key.json` — all git-ignored, kept for the design's port.
