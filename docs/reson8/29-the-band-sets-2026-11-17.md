<!-- SPDX-License-Identifier: MPL-2.0 -->
# 29 — The band's sets

**Status:** record, 2026-11-17. One dated section a set, in the order the band grew. The rules a set is built and
accepted by are the band's sets design; what is next and what is
open is `ROADMAP.md`. The first set — guitar, with the region, the directory and the finder that carry every set after
it — has its own record, [28](28-hybrid-band-region-2026-11-17.md), because it was Phase 2 and not just a set.

## The sets, at a glance

| set | identity | E1 | zones | set bytes | sectors | preset | accepted |
|---|---:|---:|---:|---:|---:|---|---|
| guitar (nylon) | 2 | 1 | 6 | 7,188 B | 2 | `nylon` | 2026-11-17, two rounds ([28](28-hybrid-band-region-2026-11-17.md) §5) |
| bass (bass) | 3 | 2 | 6 | 7,692 B | 2 (4 with guitar) | `bass` | 2026-11-17, one round (below) |
| flute (held) | 4 | 3 | 6 | 9,254 B | 2–3 (6 with guitar and bass) | `flute` | 2026-11-19, two rounds (below) |
| trumpet (held) | 5 | 4 | 6 | 9,504 B | 2–3 (9 with the three before it) | `trumpet` | 2026-11-19, two rounds (below) |
| violin (held) | 6 | 5 | 6 | 9,394 B | 2–3 (11 with the four before it) | `violin` | 2026-11-19, two rounds, 12 partials (below) |

The region: `0xC1000`, 22 sectors; since the violin (at its landed 12 partials), a 43,132 B payload and a 43,164 B
region record, the five sets' eleven sectors with 1,892 B of the eleventh spare, 46,948 B free (the trumpet left 33,720 B and 33,752 B in nine, 3,112 B
spare; the flute 24,200 B and 24,232 B in six; the bass 14,928 B and 14,960 B in four).

## Bass, the second set (2026-11-17)

**Source:** **VSCO 2 CE** — "VS Chamber Orchestra: Community Edition" (the pinned checkout's `README.md:1`) — solo
contrabass pizzicato, recorded by Sam Gossner and Simon Dalzell, repo `sgossner/VSCO-2-CE` at commit
`440300901dfe9275fd84e0b7763af1f8443ae62e`. The repository's `LICENSE` is **CC0 1.0 Universal**
(<https://creativecommons.org/publicdomain/zero/1.0/>), and its `Readme.txt` asks for credit to Versilian Studios/Sam
Gossner and Ivy Audio/Simon Dalzell and a link to the VSCO: CE homepage; `LICENSING.md` carries that line beside
guitar's, and `tools/hybrid/bass/SOURCE.txt` the four credit lines and each root's SHA-256. **VSCO 2's names run an
octave low** — its "E0" sounds E1 (41.20 Hz) and its "B2" sounds B3 — so the recording named `F#0` is MIDI 30: the set's
roots are **30, 34, 38, 40, 49, 52**, the true numbers, not the files' names.

**The set:** **six zones** — F#1 (21–32), A#1 (33–36), D2 (37–39), E2 (40–44), C#3 (45–50), E3 (51–108) — one
velocity layer, a **10 ms fade floor** and an **80 ms attack floor**, `keep_partials=12` (a voice plays no more; the
analysis fits up to 24). As calibrated: a **952 B record** (68 partials, 36 beats) and **6,740 B** of attacks —
**12,672 samples**, the zones' 2,525 / 2,274 / 2,071 / 1,993 / 1,764 / 1,764 padded to 128-sample checkpoints, i.e.
114 / 103 / 94 / 90 / 80 / 80 ms, the floor binding above E2 — **7,692 B of set**. In the payload: **guitar 7,180 B,
bass 7,684 B of body** (record + 396 B of checkpoints + 6,336 B of IMA, 4-aligned), a **16 B `HBS1` header and a 48 B
directory** (two 24 B entries) — 7,180 + 7,684 + 16 + 48 = **14,928 B**, a **14,960 B region record in 4 of the region's
22 sectors**, 1,424 B spare in the fourth. Nothing else of the region moved: its 32 B resource header, its entries'
24 B stride and `band_find` are the ones Phase 2 built.

**Why six, and not eight.** The measurement is the calibration's per-note level error against each note's own recording
(mean / p90 / worst over the fourteen pitches the library has): 3 zones 3.8 / 6.8 / 14.5 dB (D2); 4 zones 3.5 / 6.6 /
6.9; 5 zones 2.8 / 5.9 / 6.9; **6 zones 2.6 / 4.8 / 6.7 (F#2)**; 7 zones (30/34/38/40/49/52/56, 9,044 B) 2.5 / 3.6 /
6.7; 8 zones (…/56/59, 10,196 B) 2.3 / 2.7 / 6.7; the 8-zone *middle* variant (30/34/38/40/42/45/49/52, 10,330 B) 2.3 /
3.7 / 5.7. The design's §3 and §4 are why that table is evidence and not the gate: **the round accepts a set's shape**,
and the round that accepts it hears two more zone seams than the metric prices. Six is already at least as even as
guitar's **accepted** six (2.9 / 6.4 / 13.0), and the two 8-zone layouts buy 0.3 dB of mean for two more seams and
**2.5–2.6 KB (2,504–2,638 B)**. They stay measured and available: if a later round asks for one, it is a row in
`tools/band_sets.py` and a re-calibration, not a search. The worst note, F#2's 6.7 dB, is not a choice: the listed
`F#1_v1_rr2` is refused (`partial 7 dev -155`) and `F#1_v1_rr1` is the only encodable F#2.

**The round** (`build/bass-listen/`, git-ignored: `make.py` renders the pairs, `key.json` says which of A and B is
which, `answers-round1.json` is the owner's marks): **17 rows** — the fourteen pitches the library has, 28 to 59, and
three phrases (from D2, from C#3, from F#1, crossing three, two and two zone seams) — three questions a row (a
difference at all / which sounds artificial / which you would rather play), A/B a fresh coin a row, the key apart from
the page.

- **A difference heard in 7**: rows 00 E1, 02 G1, 04 C2, 07 F#2, 08 G#2, 12 G#3, 13 B3. **Every one is a note played
  from a zone whose root is elsewhere** — no root was heard as different, and no phrase was.
- **The computed tail marked artificial in 0 of 17.** The design's §4 bar, met at six zones: across the range and at
  both zone-edge sides it can be heard from, with phrases.
- **The real recording marked artificial in 2**: row 12's A (G#3, the real take) and row 13's B (B3, the real take) —
  and **the hybrid was preferred in both** (`rather play` = the hybrid in each, "either" in the other fifteen).

The owner's note: *"7 & 8's B sound muffled; 12A, 13B has weird sound in their tail"*. In rows 07 and 08 **B is the
real recording** (the key's coin), so every complaint on the page is about the source and none about the set — the same
shape as guitar's round 2, where the marks named the recordings' noise bed. Nothing moved: no root, no fade and no gain
went back to `tools/band_sets.py`, so the set is accepted after one round.

**The page's reference is the source at its own pitch, not the device's.** Its "real" side is `hs.play(hs.load(file))`
— that pitch's own recording through the device path's 22.05 kHz → 44.1 kHz step, **no pitch shift**. That is a
stricter reference than the FM-1 plays, and a different one: for a row whose pitch is not its zone's root, the FM-1 resamples
the *root's* take instead, so the eleven rows that are not a root (eight notes and the three phrases) compare the
computed tail against **the source at that pitch**, and not against the reference the device itself would use. Read the
difference counts that way.

**Two rows whose pitch has no encodable take.** 36 (C2) and 44 (G#2) have no take the record format accepts as a root —
`b7`, the zone row's u16 of B × 10⁷, is past its 65,535 for both (36's four takes: 123,144 / 80,032 / 86,749 and a
`dev -170`; 44's two: 187,791 / 177,387) — but the page's real side needs only that pitch's own recording, so rows 04
and 08 stay: a bass player hits that register. What they judge is therefore the **neighbour zone's extrapolation** —
A#1's fit two semitones up for C2, E2's four up for G#2 — not a root's fit, and the page says so on the row's
sub-line. Both were marked "a difference, the hybrid not artificial, either".

**The preset.** `tools/presets/bass.py` is **`bass`**: role `bass` (identity 3, `E1` = 2), engine `felt` (the hybrid),
the felt preset's envelope, filter and `x`, the knobs at the measured 64. Its role gives a bass track the octave a bass
is played in (`-2`: the FM-1's middle keys, F3 to G5, sound around C2), so the preset needed no octave of its own. The
factory list is **three**: `grand`, `nylon`, `bass` — `tools/gen_presets.py`'s `FILES = ["felt", "guitar", "bass"]`,
which is also the order of `PRESETS[]`, of the DSP's cases and of the knob's names.

**The numbers** (before: `main` at `b8c65fb`; after: this branch's head, native pi32v2 LLVM 23.1.5-5, `./build.sh`):

| figure | before | after | delta |
|---|---:|---:|---:|
| image | 451,272 B | **451,372 B** | +100 B (the preset's table entry) |
| package | 623,892 B | **632,084 B** | +8,192 B (the region record's third and fourth sectors) |
| region payload | 7,220 B | **14,928 B** | the bass's 7,684 B and its 24 B entry |
| region record | 7,252 B | **14,960 B** | 4 of the 22 sectors, 1,424 B spare |
| RAM code | 31,080 B | **31,080 B** | 0 |
| `.data+.bss` | 92,468 B | **92,468 B** | 0 |
| free SRAM | 18,928 B | **18,928 B** | 0 (10,736 B over the 8 KiB reserve) |
| `dsp_hash` | 199 cases | **200 cases** | the new preset and the partner rule's move, nothing else |
| `make test` | 126 ok | **126 ok** | the same groups; the checks inside `synth`, `factory` and three scenarios moved |
| CPU1's stack | 1,244 B of 2,560 | 1,244 B of 2,560 | — |

`dsp_hash`, read line by line: **`preset grand / nylon` is gone, `preset grand / bass` and `preset bass / nylon` are
new, and `preset nylon / grand` is unchanged** — no other line of the 200 moved. That is the partner table's rule
("seven places back, wrapped, over the preset count") over three presets: seven back over three is one back, so each
takes its predecessor and the band's three sets pair up in a ring — three pairs where there were two, every one a hybrid
set against another. The `hybrid_render` and `synth_pcm` gates are **bit-identical**: the piano does not move.

**A method note, and where the fix belongs.** Guitar's page peak-normalised each file of a pair separately, so the level
match on the first 0.5 s was spent again and the two sides of a pair could differ by up to **9.7 dB** at the onset;
guitar's two rounds' "a difference" answers therefore carried a loudness cue, and **its round 2's "a difference heard in
12 of 16" is the count to qualify** — its accepted verdict rests on the artificial marks and the owner's note, not on
that number. The bass's page fixes it: **one gain a pair** (`0.89 / max(|A|, |B|)`, so the matched relative level
survives and nothing clips) and the phrase pairs matched on their first 0.5 s like the notes, after which **all 17 rows
sit at 0.00 dB on the onset** (max 0.0001, the int16 quantisation). Guitar's page is not being changed — its set is
accepted — but the fix is the page's, and this round's difference answers are about the sound.

Still open from this set: nothing that the round asked for, and one thing the library decides. **What its missing pitches
leave unheard, by boundary**: of the five seams, only **44/45** is heard on both its own notes (G#2 and A2 are the
library's); the other four are heard only as a jump across them, because the note beside the seam is one the library does
not have — **32/33** as F#1 (30) to A#1 (34), 32 (G#1) and 33 (A1) missing; **36/37** as A#1 (34) to D2 (38), 37 (C#2)
missing; **39/40** as D2 (38) to E2 (40), 39 (D#2) missing; **50/51** as C#3 (49) to E3 (52), 50 (D3) and 51 (D#3)
missing. All five seams are crossed by the round's phrases (the first crosses three of them, the other two, two each),
so no seam goes unheard — but none but 44/45 is ever heard as a pair of adjacent pitches. An arco (bowed) bass, too, is
a *sustained* set and not this one (design §2).

## Flute, the first held set (2026-11-19)

**Source:** **VSCO 2 CE**, the bass's repository at the same commit (`sgossner/VSCO-2-CE`,
`440300901dfe9275fd84e0b7763af1f8443ae62e`, **CC0 1.0 Universal**, the same credit line), flute: **`susNV`**
(sustained, no vibrato) for the roots and **`susvib`** (sustained, vibrato) for their motion, velocity layer 1, round
robin 1. `LICENSING.md` carries it beside the bass's, and `tools/hybrid/flute/SOURCE.txt` the twelve files' SHA-256. The
names run an octave low, as the bass's: VSCO's `E3` sounds E4 (329.63 Hz), its `C6` sounds C7. The library has ten
pitches both folders share, sounding C4 E4 A4 C5 E5 A5 C6 E6 A6 C7.

**The set** (the held family: the held instruments design,
`tools/hybrid_cal.py build_held`): **six zones**, roots **64, 69, 76, 88, 93, 96**, motion `take` (each root's own
`susvib` take), `straight`, `bright` 0.5, `keep_partials` 12, a 40 ms fade floor and a **120 ms attack** (2,646 samples
a zone, 21 checkpoints padded). The roots are the calibration's choice by the bass's method: each candidate built
alone, every pitch rendered from it against its own `susNV` take, the score the mean |dB| level error over four windows
to 2.4 s; the best six of the nine candidates (E4..C7) are these, mean 1.03 dB, p90 1.27, worst 2.29. A root at 84–93
transposes down badly (C4 from C6 is 15 dB off), so the low half takes three roots and the top three.

As calibrated: a **678 B record** (43 partials, no beats) and **8,576 B** of attacks (16,128 samples), **9,254 B of
set**, 9,278 B with its directory entry (`test_held_set`'s bound is 20 KB with the entry). In the payload the flute is
**9,246 B of body**: guitar 7,180 + bass 7,684 + flute 9,246, a 16 B header and a 72 B directory, **24,200 B**, a
**24,232 B region record in 6 of the 22 sectors**.

Per zone (kept: the harmonics over the band's noise floor and within 60 dB of the zone's loudest, at most 12; played: in
a render at the root, 1.0–2.4 s, the voice's quiet cut at −60 dB applied):

| zone | f0 | vibrato (spike's depth) | kept | played |
|---|---:|---|---|---|
| E4 64 | 329.19 Hz | 5.38 Hz, 8.9 c | 12: 1–11, 13 | 10: 1–10 |
| A4 69 | 439.97 Hz | 4.99 Hz, 20.2 c | 9: 1–8, 11 | 7: 1–7 |
| E5 76 | 659.26 Hz | 5.29 Hz, 10.4 c | 7: 1–5, 7, 8 | 5: 1–5 |
| E6 88 | 1,318.51 Hz | 4.92 Hz, 11.5 c | 6: 1–6 | 6 |
| A6 93 | 1,760.00 Hz | 4.58 Hz, 12.9 c | 5: 1–5 | 5 |
| C7 96 | 2,093.00 Hz | 4.53 Hz, 8.6 c | 4: 1–4 | 4 |

Six kept partials are cut when the flicker dips them under −60 dB re the loudest (64's 11 and 13, 69's 8 and 11, 76's
7 and 8): kept, never heard, a few record bytes. The top three zones are short of 12 because the tail stops at 10 kHz
(the 22.05 kHz tail's Nyquist and `HYB_FMAX`).

**Round 1** (`build/flute-listen/`, git-ignored; the set then at a 249 ms attack, the partials as the spike chose them):
**25 rows** — every pitch the library has against its vibrato take, three phrases crossing the seams, motion 0 / 64 /
127, the attack at 249 against 150 and 100 ms, 12 against 8 partials, three A = B controls (clean). The computed tail
was marked artificial at **E5** (its own root), **A5** (from E5), **C7** (its own root; still preferred) and the
**C6–C7 phrase**; every other note and phrase passed. Motion 64 was preferred to 0 and to 127; 12 against 8 partials,
no difference; the attack lengths were heard as different, either preferred, 100 ms marked artificial once (a
phrase). What it led to:

- **The partial choice (Task 5a, `f1b22d9`, `637cc96`).** Zone 76 had kept harmonics 9–15 and zone 69 19–22 that were
  the breath's noise measured at harmonic frequencies, through a heterodyne that leaked between harmonics. The
  heterodyne is now leak-free (a fractional two-period triangle), and a held set keeps a harmonic only 3 dB or more
  over its band's floor.
- **The quiet cut (Task 5c, `7c55ba7`, `f47f94e`).** The voice's quiet cut, −40 dB under the loudest partial and for
  good, was a keyed set's decay rule; on the flute it silenced most of what the zones kept (E5 played 3 partials, A6 2,
  C7 3 — exactly the zones marked artificial). A held voice cuts at −60 dB, a partial still rising through its glide is
  judged at its held level, and `build_held` keeps nothing under −60 dB of the zone's loudest.
- **The breath knob (Task 5b), built and removed (Task 5d, `c0e42ce`).** The owner heard the longer attack carry more
  of the breath and asked for both, as a knob: eight joins a zone, 100–240 ms, in decay's slot.

**Round 2** (`build/flute-listen-2/`, git-ignored; after 5a and 5c, the set at 240 ms with the joins): **14 rows** — E5,
A5, C7 and the C6–C7 phrase at breath 200 ms against their vibrato takes; E4, A4 and C6 as anchors; breath 240 against
100 and 120 ms on E4 held and on the E4–E5 phrase; C7 at breath 100 ms against its take; two A = B controls (clean).
**The computed tail was marked artificial in none.** The hybrid was preferred at C7 (both rows), the C6–C7 phrase, A4
and E4, and **the recording was marked artificial at C7**. Breath 240 against 120 and 100 ms: no difference in three of
the four rows, 120 preferred on the phrase. The owner removed the knob (Task 5d) and chose **120 ms**: the set lands at
that attack, one join a zone. The round's 120 ms renders were the 240 ms record joined at 120 ms — the crossfade ending
where the landed set's does, its partials fitted there — so the landed set is the sound that round heard, not a new one.

**What C7 cannot have** (a look at its top zone against the recording's long FFT before the codec): its H1–H4 match
the `susNV` take within 2 dB, but the take's H5 and H6 (−40 and −46 dB, 11–13 dB over its floor, about −38 dB of the
note's energy) are above the tail's 10 kHz; and the take's harmonics flicker 5–9 dB with the breath, barely tied to the
pitch, where the hybrid's flicker follows the vibrato. No noise bed (the design's rule), so four sines and a vibrato
carry it. The round preferred the hybrid there anyway.

**The preset.** `tools/presets/flute.py` is **`concert`** — `flute` is the PM engine's preset already, and a name is
the table's key: role `lead`, engine `felt` (the hybrid), `E1` = 3, the knobs at 64, a held amp envelope (attack 0,
sustain 127, release 40: the rounds had no release rows), no track filter, `x` = (64, 64, 0, 64), motion 64.
`tools/gen_presets.py`'s `FILES` puts it fourth, after the bass, so the factory list is twenty-seven and PM's and the
pulse's presets each move one place.

**The numbers** (before: this branch at `340fced`, the flute's row out; after: the row and the preset in; native pi32v2
LLVM 23.1.5-5, `make build`):

| figure | before | after | delta |
|---|---:|---:|---:|
| image | 460,264 B | **460,312 B** | +48 B (the preset's table entry and the set's name) |
| package | 632,084 B | **640,276 B** | +8,192 B (the region record's fifth and sixth sectors) |
| region payload | 14,928 B | **24,200 B** | the flute's 9,246 B and its 24 B entry |
| region record | 14,960 B | **24,232 B** | 6 of the 22 sectors, 344 B spare |
| RAM code | 27,896 B | **27,896 B** | 0 |
| `.data+.bss` | 91,972 B | **91,972 B** | 0 |
| free SRAM | 17,488 B | **17,488 B** | 0 |
| `dsp_hash` | 333 cases | **334 cases** | `preset concert / wide pad`, new; nothing else |
| CPU1's stack | 1,120 B of 2,560 | 1,120 B of 2,560 | — |

`dsp_hash`, read line by line: one new line, **`preset concert / wide pad`**, and none of the 333 moved. The partner
table is by position, so the flute's entry goes in at 3, where its preset does, and every other preset keeps the partner
it had; the flute takes the rule, seven places back over twenty-seven, wide pad. The piano, guitar and bass are
bit-identical (`hybrid_render`, `synth_pcm`, their records and fixtures). The suites that move with the list: `synth`'s
and `factory`'s preset counts and places (twenty-seven, `concert` fourth, PM from 4 and the pulse from 17), `synth`'s E1
names (piano, guitar, bass, flute), `flash_map`'s region entry (family 1 or 2), and the dump golden's three factory
numbers (`#16 "flute"` → `#17`, `#13 "pm pad"` → `#14`, `#9 "organ"` → `#10`; a stored project names its preset, so
none changes sound).

**The name and the release (after the landing).** The owner **dropped PM's `flute`**, and the
hybrid's preset took the name: `concert` is now **`flute`**, and PM has twelve presets. And the release 40 — about
18 ms (`env_seconds`: 0.001 × 2^(13.2877 × v / 127)) — "doesn't sound right at all": it is now **81**, about **355 ms
to −60 dB**, the spike's T60 of 0.35 s that every spike round and both flute rounds released with (the held design's
§4), so the preset ends a note as the rounds heard it end. The factory list is **twenty-six** again: `grand`, `nylon`,
`bass`, `flute` on the hybrid, PM's twelve from 4, the pulse's ten from 16.

`dsp_hash`, read line by line (333 cases, as before the flute):

- **gone:** `preset flute / organ` (PM's flute), `preset concert / wide pad` (renamed below);
- **renamed:** `preset flute / wide pad` — at release 40 its hash is `concert`'s, `4352d4e74bce9f55`, bit for bit (checked
  before the release moved); at 81 it is `89cebcf13562a6e5`, the release's move and nothing else;
- **the partner rule's moves:** PM's flute was the partner of two presets, which take the rule over twenty-six, seven
  places back: `preset pulse pluck / flute` → **`preset pulse pluck / pm lead`**, `preset wide pad / flute` →
  **`preset wide pad / pm brass`**;
- none of the other 329 moved.

What else moved with it: `tests/host/engines_match.py`'s frozen patches lose PM's flute (eighteen, not nineteen); the
`synth` and `factory` preset lists (twenty-six, `flute` fourth); and **two bands**, which name their presets: parlour's
T5 and dusty's T6 were PM's flute and are now the hybrid's held flute (`tests/scenarios/new_band.xy`: engine 2, E1 3),
and so is the dump golden's T5, a parlour draw (its T5 block: engine, knobs, envelopes, filter, LFO). The bands' load
figures ([33](33-new-project-bands-2026-11-18.md)) were measured with PM's flute in those two slots and are not
re-measured here. Image 460,260 B (−52 B: PM's preset entry and its name), package 640,276 B, RAM unchanged.

Still open from this set: a flute is played one note at a time and the preset is `poly`, as the other instruments are;
a `mono` question is the next round's, if one is asked for; and parlour's and dusty's load with the held flute in them.

## Trumpet, the second held set (2026-11-19)

**Source:** **VSCO 2 CE** at the bass's and the flute's commit (`sgossner/VSCO-2-CE`,
`440300901dfe9275fd84e0b7763af1f8443ae62e`, **CC0 1.0 Universal**, the same credit line), trumpet: **`sus`** (sustained,
straight) for the roots and **`susvib`** (sustained, vibrato) for their motion, velocity layer 1, round robin 1, as the
spike took them. `LICENSING.md` carries it beside the flute's, and `tools/hybrid/trumpet/SOURCE.txt` the twelve files'
SHA-256. The names run an octave low, checked against pitch (every take's f0 within a tenth of a semitone of its name
plus twelve): VSCO's `F2` sounds F3 (174.6 Hz), its `C5` sounds C6. The library has ten pitches both folders share,
sounding **F3 A3 C4 D#4 G4 A#4 D5 F5 A5 C6** — the plan's F#3 is a semitone high; F3 is the lowest take — and a
vibrato take at F4 with no straight one.

**The set:** **six zones**, roots **53, 60, 63, 67, 70, 74** (F3 C4 D#4 G4 A#4 D5), motion `take`, `straight`, `bright`
1.5, `keep_partials` 12, a 40 ms fade floor and the **120 ms attack** (2,646 samples a zone). The roots are the
calibration's choice by the bass's and the flute's method (each of the ten candidates built alone, every pitch rendered
from it at motion 0 against its own `sus` take, the mean |dB| level error over four windows to 2.4 s): the best six are
these, **mean 1.01 dB**, p90 2.06, worst 2.36. Every good layout keeps F3 at the bottom, and none puts a root above D5:
the A5 and C6 takes score badly even on their own notes (3.15 and 2.73 dB), and D5 transposes up well (F5 0.64, A5 0.81,
C6 2.03 dB). So the top zone runs 73 up, and F5, A5 and C6 are D5 up 3, 7 and 10 semitones.

As calibrated: a **928 B record** (68 partials, no beats) and **8,576 B** of attacks, **9,504 B of set**, 9,528 B with
its directory entry. In the payload the trumpet is **9,496 B of body**: guitar 7,180 + bass 7,684 + flute 9,246 +
trumpet 9,496, a 16 B header and a 96 B directory, **33,720 B**, a **33,752 B region record in 9 of the 22 sectors**. A
violin at the 20 KB bound would still fit (about 54 KB, 14 sectors).

Per zone (kept: over the band's floor and within 60 dB of the zone's loudest, at most 12 — every kept partial stands
3–45 dB over its floor; the trumpet has no breath noise between its harmonics for the choice to mistake; played: in a
render at the root, 1.0–2.4 s, motion 64, the voice's −60 dB cut applied; the vibrato is the take's, the depth the
spike's figure the record writes):

| zone | f0 | vibrato (written depth) | kept | played |
|---|---:|---|---|---|
| F3 53 | 174.67 Hz | 5.68 Hz, **20.5 c** (the take's 41.0 at half) | 12: 1–12 | 12 |
| C4 60 | 261.55 Hz | 6.41 Hz, 14.5 c | 12: 1–11, 13 | 11: 1–11 |
| D#4 63 | 311.49 Hz | 4.04 Hz, 5.5 c | 12: 1–11, 14 | 10: 1–10 |
| G4 67 | 393.63 Hz | 5.55 Hz, 10.0 c | 12: 1–12 | 12 |
| A#4 70 | 465.98 Hz | 3.52 Hz, 5.7 c | 12: 1–12 | 12 |
| D5 74 | 587.02 Hz | 5.31 Hz, 3.7 c | 8: 1–8 | 7: 1–7 |

Four kept partials are cut under −60 dB re the loudest (60's 13, 63's 11 and 14, 74's 8): kept, never heard. D5's zone
is dark — H2 −11 dB, H3 −20, H4 −33 — the soft layer's colour; F3's is the brightest (H2 the strongest, H1–H5 within
11 dB).

**Round 1** (`build/trumpet-listen/`, git-ignored): **20 rows** — every pitch the library has (F3 to C6, F4 from the
D#4 zone) against its vibrato take, three phrases crossing the seams (F3–D#4, D#4–A#4, A#4–A5), motion 0 against 64
once a register (F3, G4, D5), C6 from D5 against a scratch set with its own C6 root, two A = B controls (clean). **The
computed tail was marked artificial in none.** The hybrid was preferred at **F5**, at **C6** (from D5) and on the
**D#4–A#4 phrase**; the recording at **F3**, **A3** and **C4**. C6 from D5 against its own root: no difference, so D5
stays the top root. Motion 64 was preferred at G4, either at D5; at F3 the owner: "the vibrato is a bit too much, but
straight is too flat". F3's take is the outlier — 41 cents written (35.6 corrected) where the others measure 4–15, the
player's own vibrato on the lowest note, and a crude pitch track of the take agrees.

**F3 at half depth.** A held row's motion takes a depth factor a root (`motion["depth"]`, one factor or `{root:
factor}`, 1 for a root it does not name; `instruments.depth_of`, checked by `validate`), the borrow's existing `depth`
generalised; `build_held` scales the written `vib_depth` by it and nothing else, and the voice's flicker, in dB a cent,
follows the smaller vibrato by itself. The trumpet's row carries `{53: 0.5}`: F3's code goes from 164 (41.0 c) to **82
(20.5 c)**, every other byte of the set unchanged. **Round 2** (`build/trumpet-listen-2/`, git-ignored): **4 rows** — F3
held at half depth against its take, half against full depth, A3 (in the F3 zone) against its take, an A = B control
asking the depth question (clean). Half depth was preferred to full; F3 against its recording is now **either** (round
1 preferred the recording); A3 still prefers the recording, not marked artificial. The owner reads "either" here as
often meaning he likes the texture he would play, not that the two cannot be told apart.

**The preset.** `tools/presets/trumpet.py` is **`trumpet`**: role `brass`, engine `felt` (the hybrid), `E1` = 4, the
knobs at 64, a held amp envelope (attack 0, sustain 127, release **81**, about 355 ms to −60 dB, the T60 both rounds
released with), no track filter, `x` = (64, 64, 0, 64), motion 64. `FILES` puts it fifth, after the flute: the factory
list is twenty-seven, `grand`, `nylon`, `bass`, `flute`, `trumpet` on the hybrid, PM's twelve from 5, the pulse's ten
from 17. No preset was named `trumpet` before, and no band names one, so no band resolves differently.

**The numbers** (before: `0116388`; after: the row, the preset and the depth factor in; native pi32v2 LLVM 23.1.5-5,
`make build`):

| figure | before | after | delta |
|---|---:|---:|---:|
| image | 460,260 B | **460,336 B** | +76 B (the preset's table entry and the set's name) |
| package | 640,276 B | **652,564 B** | +12,288 B (the region record's seventh to ninth sectors) |
| region payload | 24,200 B | **33,720 B** | the trumpet's 9,496 B and its 24 B entry |
| region record | 24,232 B | **33,752 B** | 9 of the 22 sectors, 3,112 B spare |
| RAM code | 27,896 B | **27,896 B** | 0 |
| `.data+.bss` | 91,972 B | **91,972 B** | 0 |
| free SRAM | 17,488 B | **17,488 B** | 0 |
| `dsp_hash` | 333 cases | **334 cases** | `preset trumpet / supersaw`, new; nothing else |
| CPU1's stack | 1,120 B of 2,560 | 1,120 B of 2,560 | — |

`dsp_hash`, read line by line: one new line, **`preset trumpet / supersaw`**, and none of the 333 moved. The trumpet's
partner entry goes in at 4, where its preset does; it takes the rule, seven places back over twenty-seven, supersaw.
The piano, guitar, bass and flute are bit-identical (their records, fixtures, `hybrid_render`, `synth_pcm`). What moved
with the list: `synth`'s and `factory`'s preset counts and places, `synth`'s E1 names (piano, guitar, bass, flute,
trumpet), and the dump golden's two factory numbers (`#14 "pm pad"` → `#15`, `#10 "organ"` → `#11`; a stored project
names its preset, so none changes sound).

Still open from this set: the recording preferred at **A3 and C4** (the F3 zone's transposed note and C4's own root;
neither marked artificial), and **the soft layer's dark top** — D5 to C6 are the v1 takes' colour, and a louder layer
would be brighter; `bright` only tilts the breath's motion, not the held level. As with the flute, the preset is `poly`.

## Violin, the third held set (2026-11-19)

**Source:** the **University of Iowa Electronic Music Studios' Musical Instrument Samples**, violin 2012 (Lawrence
Fritts), arco, **mf**, mono — chromatic scale files, one note after another. The collection is not a CC0 deed and not a
repository: its page says the recordings "may be downloaded and used for any projects, without restrictions", so this
source is **pinned by hash** — each downloaded file's URL, SHA-256 and fetch date are in
`tools/hybrid/violin/SOURCE.txt`, and `LICENSING.md` carries the line, "pinned by hash", beside VSCO's. The cut is a
committed step, `tools/iowa_cut.py` (`uv run --with numpy python tools/iowa_cut.py IN.aif OUT_DIR`, an `.aif` through
`afconvert`): a note is a region above −45 dB of the file's peak, 20 ms frames, gaps under 0.3 s bridged, regions under
1 s dropped, numbered from the file name's range and its pitch checked within 60 cents. It refuses three of the takes,
each with two notes merged — `sulG.G3B3` (note 1, +108 cents), `sulG.C4B5` (note 8, +105) and `sulE.C6B6` (note 4, +96)
— because the digital silence the bridge crosses there is **0.189 s** (`sulG.G3B3`), **0.296 s** (`sulG.C4B5`) and
**0.129 s** (`sulE.C6B6`), and the bridge is 0.3 s; a smaller bridge is no answer, since `sulD.D4B4`'s notes have 0.3 s
dips *inside* them. So there is no take below D4 and none at B6, and the clean cuts run **D4..A#6 and C7..E7**.

**The motion:** **VSCO 2 CE**'s solo violin, **`Arco Vib`** (`*_f`), at the bass's, the flute's and the trumpet's commit
(**CC0 1.0**, the same credit line): its vibrato rate and each partial's flicker, at **half** its measured depth
(round 2's "vibrato added"), the nearest of its files to each root; no VSCO violin audio is in the region. Unlike VSCO's
flute and trumpet, **these names sound as written**, measured: G3 is 195.9 Hz (MIDI 55), C7 2109.3 (96) — so the row
maps them by sounding note.

**The set:** **six zones**, roots **62, 68, 76, 84, 89, 93** (D4 G#4 E5 C6 F6 A6), motion `borrow` at depth 0.5,
`straight`, `bright` 0.5, `keep_partials` **12**, a 40 ms fade floor and the **120 ms attack** (2,646 samples a zone).
The plan pinned 16, and the set was built and heard that way; the round's 12-against-16 rows tied four times (below), and
the device then measured sixteen held voices at **72 % with 12** against **83 % with 16** — so 12 landed (owner,
2026-11-19). The voice's own width followed it
(the KMAX plan): one cap, `HYB_KMAX` 12 for both families, the state
**1,328 B a voice** and **4,096 B of the pool back**, every render bit-identical — the piano's 24-partial zones still
play their strongest twelve, so the width nobody plays is no longer paid for.
The roots needed a different measure from the bass's, the flute's and the trumpet's. **The per-note level error is flat
in transposition distance here** — 0.93 dB at 0 semitones, 1.00 at 3, 1.05 at 5, 1.03 at 9–12 — and it is a
**gain-matched envelope score** (the comparison matches gain over 0.5–2.4 s, so a take's own loudness is divided out;
unmatched, the takes' device-path levels span 10.5 dB), which leaves it a note's own shape rather than the root's. The
**timbre** error does discriminate, and is asymmetric: median 6.4 dB at 1–2 semitones, 8.9 at 6, 11.8 at 12, and 3–6
semitones **up** costs 7.6 dB against 14.0 **down** (a high root moved down loses its partials: C7 at D4, 45 dB). And
**the crossfade's handover** does: a first ladder (62/68/73/82/89/93) scored better on timbre but its C#5 and A#5 takes
start 30 dB under their sustain, so the tail began 17 dB under the recorded attack and swelled 48 dB over its glide.
Measured per candidate root, those steps and rises screen the roots: the taken six sit at +1.3/+4.5/−3.1/+3.1/+8.3/+2.5
dB steps and +5.0/+8.1/+11.3/+3.6/+11.1/+15.5 dB rises to 0.5 s, and their timbre cost over 62..96 is 5.85 dB mean.

The three screens, in the order the row was chosen by (`build/violin-layouts.py`, git-ignored, prints them; the caches
are `build/violin-layouts.json` and `build/violin-xfade.json`): a take that reproduces its own note (own-note level error
≤ 1.5 dB and timbre ≤ 2.5 dB, 21 of the 34 takes in D4..C7, of the 38 clean cuts in all), a handover that neither dips
nor swells (|step| ≤ 10 dB and a rise to
0.5 s ≤ 18 dB, 13 of those 21), then six roots whose device-path levels are within 5 dB, first root D4, gaps 4–10
semitones and the top at F#6 or above — six ladders pass all three (two of them end at G6 or G#6), and the taken one has
the lowest timbre cost.

**Nothing above A6 is a root**, and not because the takes are bad. D#7 and E7 render with one partial: the voice takes
its 11.025 kHz tail when at most two partials stand over 3.4 kHz (`HYB_TAIL11`), those two are the only partials these
pitches have, and at 11.025 kHz the voice admits a partial only below **3.4 kHz** (`h->on[q] = hz < (h->two ?
HYB_TAIL11 : HYB_FMAX)`), so H2 at 5.0 kHz and H3 at 7.6 kHz go — not because they are past the tail's 5.5 kHz
Nyquist. Forced onto the 22.05 kHz tail the same two records measure
**0.52 dB and 0.71 dB** against their own takes where the shipped path measures 59.1 and 63.7. C7 renders on the 22.05 kHz
tail and is fine (1.2 dB), but its handover is the worst of any take (a −44.9 dB step, a +47.7 dB rise), so it is not a
root either. What lies above the roots is therefore untested by ear, not unrenderable: at MIDI 96 from the A6 root the
voice plays four partials.

As calibrated at 12: a **818 B record** (57 partials, no beats) and **8,576 B** of attacks — **9,394 B on disk**,
**9,386 B** in the payload (below) and **9,418 B** with its 24 B directory entry. In the payload the violin is
**9,386 B of body** — 818 B of record, 504 B of checkpoints and 8,064 B of IMA (the `.atk` file's 8-byte header is not
stored) — so: guitar 7,180 + bass 7,684 + flute 9,246 + trumpet 9,496 + violin 9,386, with the flute's 678 B and the
violin's 818 B records each padded 2 B to 4, a 16 B header and a 120 B directory, **43,132 B**, a **43,164 B region
record in 11 of the 22 sectors** (1,892 B spare in the eleventh, 46,948 B free of the payload's 90,080 B).

Per zone (kept: over the band's floor and within 60 dB of the zone's loudest, at most 12 — the choice is the analysis's,
and the breath's noise is not a harmonic here; played: in a render at the root, 1.0–2.4 s, motion 64, the voice's −60 dB
cut applied; the vibrato is the borrowed one, the depth the spike's figure at half):

| zone | f0 | vibrato (written depth) | kept | played |
|---|---:|---|---|---|
| D4 62 | 294.48 Hz | 5.75 Hz, 11.25 c (VSCO's 22.4 at half) | 12: 1 7 2 8 11 3 10 4 6 9 5 14 | 11 (14 is cut, −31 dB held) |
| G#4 68 | 427.77 Hz | 5.35 Hz, 13.25 c | 12: 1 5 2 4 3 8 6 7 11 10 12 13 | 12 |
| E5 76 | 659.45 Hz | 5.85 Hz, 13.75 c | 12: 3 4 5 2 1 7 6 11 12 8 10 14 | 12 |
| C6 84 | 1034.00 Hz | 5.85 Hz, 14.75 c | 9: 1 3 2 4 9 6 7 8 5 | 9 |
| F6 89 | 1377.76 Hz | 5.45 Hz, 13.75 c | 7: 2 3 1 4 6 5 7 | 7 |
| A6 93 | 1770.91 Hz | 6.50 Hz, 7.00 c | 5: 1 2 5 3 4 | 5 |

**Fifty-six of the 57 kept partials play**: only D4's fourteenth harmonic is missing, and not because of the quiet rule
— it sits at about 4.12 kHz, and D4's zone takes the voice's 11.025 kHz tail (at most two of its partials stand over
3.4 kHz), whose admission line is 3.4 kHz; a partial above it is not rendered at all (this is also the D#7/E7 mechanism
above). The high zones keep fewer because the analysis stops at 10 kHz — nine
harmonics fit at C6, five at A6 — and the low zones keep the twelve the row asks for. The takes' intonation is a
person's: D4 +4.8 cents, G#4 +51.2, E5
+0.5, C6 −20.8, F6 −23.9, A6 +10.7. The set is tuned (`fine` corrects each root, so every key plays at its note; the
51-cent root's attack is resampled 3 %), but a round row against a detuned take shows a pitch difference the model did
not cause.

**The round** (`build/violin-listen/`, git-ignored): **23 rows**, and **it opens with the top end** — the spike's
round 3 marked Iowa's A5 artificial, so A5 and up came first: C6, A6, B5, E6, F6, A5, G6 and C7, each the set against
that pitch's own recording. Then six held notes below A5 (G#5, F#5, E5, C5, A4, D4), three phrases crossing the seams
(D4 E4 G4 A4; C#5 E5 A5; B5 C6 E6), the A4 C5 E5 chord against the three Iowa notes summed, **16 against 12 partials**
on A4 and on the chord (the owner's row: a scratch record with `keep_partials` 12), the motion knob at E5 (0 against
64), and two A = B controls (A4 held, the hybrid twice; C6 held, the recording twice) — both clean. The page states each
recording's pitch offset, because those are heard.

The owner's marks, read against the key (the page's line in full and the decoded table are in the task's report):
**every one of the eighteen rows that played a recording played a difference, and the hybrid was preferred in all
eighteen** — the top end, both anchors, all three phrases and the chord; the recording was preferred in none; the two
rows without a difference are the 12-against-16 pair. **Artificial was "neither" in all twenty-three**, so **the computed tail was marked
artificial in none**. The opposite of spike round 3, where Iowa's A5 was marked artificial and preferred. Motion 64 was
preferred to 0. **16 against 12 partials: no difference** at A4 or on the chord — the first of the four times the pair
was asked. No mark asked for a change to the set.

**Round 2** (`build/violin-listen-2/`, git-ignored) followed the review of that round, which found its coverage short:
fourteen of the 34 pitches the takes cover, motion 0 against 64 only, and **no phrase across the 68|76 seam**, where
C5 → C#5 steps **−4.3 dB at velocity 100 and −10.4 dB at velocity 20**. The second page is **46 rows**: A5 to C7 first
(all fifteen), every other pitch the takes cover, **one phrase across each of the five seams** (65, 72, 80, 86, 91 — the
C5→C#5 one is `A#4 C5 C#5 E5`), the chord, 16 against 12 twice, **motion 0↔64 and 64↔127**, and two controls whose
duplicated questions sit inside the shuffled block. **The hybrid was preferred in all 40 rows that played a recording; the
recording in none**; the two partial-count rows and motion 64 against 127 were "either", and the identical-file controls
were no-difference, either (2 of 2). So the seam is not heard as a defect, the range is covered end to end, and the
knob's top is not a question.

**The device run** (unit 2, 0FD2; `make backup` first, then `make flash`; log `no crash recorded`,
`rails boot 0B 1B now 0B 1B x0`, `clock boot sys 02`, `pll1 00000000`, `instruments: OK`, `advertise: FM-1 0FD2`):
sixteen voices held for 60 s at 180 bpm through `tools/measure_load.sh`, every row with 16 voices, no guard trip and no
dropout. **`main` was flashed and measured too**, so the baseline is a build, not an inference:

| build and sound (16 voices held, 180 bpm, 60 s) | load | peak | `aud all` |
|---|---:|---:|---|
| `main` (`37b996a`), grand | 63 % | 67 % | `3635/4554 3495/4396` |
| this branch, grand | 63 % | 66 % | `3650/4817 3513/4669` |
| this branch, flute (12 partials) | 72 % | 75 % | |
| this branch, trumpet (12) | 77 % | 83 % | |
| this branch, **violin, 16 partials** (as planned) | **83 %** | 85 % | `4927/6006 4788/5852` |
| this branch, **violin, 12 partials** (as landed) | **72 %** | 78 % | |

The keyed path is bit-identical, so the two grand rows met where they should; what the branch adds is the held sets'
cost, and the violin's twelve partials sit where the flute's twelve do.

The violin's 12-against-16 rows had already tied four times by ear; the device put eleven points of load between them, so
the set went to 12 and the row, record, fixture and `dsp_hash` case were rebuilt for it. The owner
heard the sounds and liked them.

**The owner, the same day: "i don't think whether it's artificial or not is important at all."** The third mark is
retired from the rounds that follow, and a set's acceptance is the *preference*, not a mark of artificiality — which is
what the flute's and the trumpet's rounds already decided with too.

**The preset.** `tools/presets/violin.py` is **`violin`**: role `strings`, engine `felt` (the hybrid), `E1` = 5, the
knobs at 64, a held amp envelope (attack 0, sustain 127, release **81**, about 355 ms to −60 dB, the T60 the round
released with), no track filter, `x` = (64, 64, 0, 64), motion 64. `FILES` puts it sixth, after the trumpet: the factory
list is twenty-eight, `grand`, `nylon`, `bass`, `flute`, `trumpet`, `violin` on the hybrid, PM's twelve from 6, the
pulse's ten from 18 and wide pad at 24. No preset or band was named `violin`.

**The numbers** (before: `85ae733`; after: the row and the preset in; native pi32v2 LLVM 23.1.5-5, `make build`):

| figure | before | after | delta |
|---|---:|---:|---:|
| image | 460,336 B | **460,392 B** | +56 B (the preset's table entry and the set's name) |
| package | 652,564 B | **660,756 B** | +8,192 B (the region record's tenth and eleventh sectors) |
| region payload | 33,720 B | **43,132 B** | the violin's 9,386 B of body, its 2 B alignment and its 24 B entry (9,412 B) |
| region record | 33,752 B | **43,164 B** | 11 of the 22 sectors, 1,892 B spare, 46,948 B free |
| RAM code | 27,896 B | **27,896 B** | 0 |
| `.data+.bss` | 91,972 B | **91,972 B** | 0 |
| free SRAM | 17,488 B | **17,488 B** | 0 |
| `dsp_hash` | 334 cases | **335 cases** | `preset violin / pulse stab`, new; and it alone moves when the set goes to 12 (`ef43fb11…` → `29533ea1…`, its level 530 → 529.7) |
| CPU1's stack | 1,120 B of 2,560 | 1,120 B of 2,560 | — |

`dsp_hash`, read line by line: one new line, **`preset violin / pulse stab`** (`ef43fb11ceee1f0d`), and none of the 334
moved. The violin's partner entry goes in at 5, where its preset does; it takes the rule, seven places back over
twenty-eight, `(5 − 7) mod 28 = 26`, pulse stab. The piano, guitar, bass, flute and trumpet are bit-identical (their
records, fixtures, `hybrid_render`, `synth_pcm`). What moved with the list: `synth`'s and `factory`'s preset counts and
places, `synth`'s E1 names (piano, guitar, bass, flute, trumpet, violin), and the dump golden's two factory numbers
(`#15 "pm pad"` → `#16`, `#11 "organ"` → `#12`; a stored project names its preset, so none changes sound).

Open from this set: **what the set does above C7** is untested (the record's top zone runs 92–108, as every set's last
zone runs to 108, and at MIDI 105–108 the voice plays two partials; D#7 and E7 are unreachable on the 11.025 kHz tail
the voice picks there; the round stopped at C7); the **C5–C#6 register's
attack** — the E5 root passes the handover screen, but at +11.3 dB it still swells a little more than the low zones; the
**recordings' own intonation** (up to a quarter tone — G#4 is +51.2 cents, A#6 +31.2 — and the A4 C5 E5 chord's C5
+15.6, so the summed chord is sour against
the set's in-tune one — that row is the mark it is despite the recordings, not because of them); and the **12-partial
scratch record** only reaches the low half, so the owner's row said nothing about the top register's partial count.
