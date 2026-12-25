# Paper Lantern & Slow Tide

Two melodic LOOM-8 compositions, each about three minutes. The songs have written
eight-bar lead phrases, voiced keyboard harmony, a bass part, a separate refrain
and bridge, and a final refrain with additional answering phrases. All changes
are stored in patterns, scenes and the song: no external performance script.

| Song | Style | Tempo | Length | Device destination |
| --- | --- | --- | --- | --- |
| Paper Lantern | Dreamy broken beat | 108 BPM | 80 bars, 2:57.8 plus tail | Slot 5 |
| Slow Tide | Downtempo | 86 BPM | 64 bars, 2:58.6 plus tail | Slot 6 |

## Today: the pair on this firmware (2026-11-25)

Both were written on presets and a sample bank the firmware no longer has, so the scores stopped at their first
preset. `melodic_pair.py` writes them again in `songkit.py` with every part, harmony, groove, scene and mix setting
as before and today's nearest sounds:

| Track | Paper Lantern then → now | Slow Tide then → now |
| --- | --- | --- |
| T2 bass | finger bass → `e-bass` | round sub → `pulse bass` |
| T3 keys | mellow EP → `e-piano` | dusty keys (sample) → `dusty keys` (PM) |
| T4 lead | breath lead → `flute` | soft lead → `soft square` |
| T5 pad | saw pad → `wide pad` | glass pad → `pm pad` |
| T6 answers | marimba → `mallet` | koto → `nylon` |
| T7 chimes | glass bell → `bell` | toy keys → `glass keys` |
| T8 percussion | CR-78 → the Twill kit | CR-78 → the Twill kit |

The CR-78's models went with the GPL crop (`adce9cf3`); a key saved on one now plays the kick. Slow Tide's Velvet kit
is today's, whose fifth key is model 3 where the 2026-11-05 one had the sampler's model 10 (also a kick now). Checked
against the old scores with the sounds swapped (`tools/demos/score_diff.py`): song slot by slot, every track's
notes, hits, locks, conditions, nudges, pattern options and mutes are the same. Each starts from a pinned band, the
one whose kit is its own (`parlour`: Linen; `dusty`: Velvet), so nothing is left to NEW PROJECT's draw. The scores
save nothing: `tools/song_to_unit.py` puts them in a unit's slots (on unit 1, 4 and 5; the 2026-11-05 delivery used
5 and 6).

Two mix changes, both measured: the quiet parts' faders are set again, since at the 2026-11-05 values today's sounds
sat 20..37 dB under the mix (each now where its role sits while it sounds: pad 12 dB under, answers 10, chimes 14,
percussion 16); and Slow Tide's pad is `pm pad`, not `shimmer`, which turned out to fade out within a few steps of a
held chord (silence under the intro's keys, 21 gaps). Left: one 250 ms breath at Slow Tide's bridge (91.8 s).

`python3 tools/demos/melodic_pair.py --check` writes both and renders them with each paragraph's peaks: Paper
Lantern 11 synth voices and 70 % modelled load at most (the final refrain), Slow Tide 10 and 62 %.

Both faults above were found by hand with stems; `--check` now hears them itself (songkit's `Song.check`). It renders
each track alone as well (`render.sh` STEMS=1's stems, side by side: some 4 s a song where the render alone took 2), and
each paragraph's line carries every track's dB under the mix while it sounds (`analyze.py` levels(): its RMS against
the stems' sum over the blocks it sounds in, within 30 dB of its own loudest), then a warning for a track 18 dB or more
under, for one that sounds through under 45 % of its held notes (those of half a bar or longer), and for a gap in the
mix (250 ms or more under -50 dBFS):

```text
   7 bridge a voices  8 of 16  load  56 %  under the mix: T1 9 T2 2 T3 8 T4 9 T5 10 T6 9
       warning: the mix is silent 250 ms or more at 91.84 s (0.25 s)
```

That is Slow Tide today (the bridge's breath, its one warning; Paper Lantern has none: every part 13 dB under at most).
At the 2026-11-05 faders with `shimmer` the same paragraph read:

```text
   7 bridge a voices  8 of 16  load  56 %  under the mix: T1 9 T2 2 T3 8 T4 8 T5 29 T6 20
       warning: 18 dB or more under the mix while it sounds: T5 29 dB, T6 20 dB
       warning: sounds through under 45 % of its held notes (dies away under them): T5 36 %
       warning: the mix is silent 250 ms or more at 91.75 s (0.34 s), 97.33 s (0.34 s), 100.12 s (0.34 s)
```

(38 warnings over the song, all 21 gaps among them; Paper Lantern at its old faders, 21.) The limits and why they sit
where they do are in `songkit.py` (MIX_UNDER_DB, MIX_HELD). The levels need numpy and scipy: `--check` runs
`analyze.py` in its own Python when that has them, else through `uv run --with numpy --with scipy`; with neither it
prints the peaks alone.

## Paper Lantern

Warm rayon electric piano, cane breath lead, a finger bass, quiet CZ strings,
marimba answers and glass-bell punctuation. The Linen kit provides the broken
beat; restrained CR-78 percussion joins the final refrain.

Verse: Dm9 – G13 – Cmaj9 – A7, then Dm9 – G13 – Cmaj9 – C6.
Refrain: Fmaj9 – Em7 – Am9 – G13, then Dm9 – G13 – Cmaj9 – Cmaj9.
Bridge: Bbmaj9 – Fmaj7 – Am9 – C6, then Fmaj9 – Dm9 – G7sus – G13.

An eight-bar instrumental introduction leads to the verse and refrain. The bridge
quiets the drums and broadens the notes. A short verse reprise precedes a fuller
final refrain; piano and strings close the piece on C major.

## Slow Tide

Sampled dusty piano and a soft knit lead over a round sub and a rayon glass pad.
Koto replies, sparse toy-key chimes, the Velvet kit and occasional CR-78 percussion
give this piece a slower, more spacious character.

Verse: Cm9 – Abmaj9 – Ebmaj9 – Bb13, then Fm9 – Abmaj9 – Ebmaj9 – G7(b9).
Refrain: Ebmaj9 – Bb/D – Cm9 – Abmaj9, then Fm9 – Bb13 – Ebmaj9 – Eb6.
Bridge: Dbmaj9 – Abmaj9 – Eb/G – Bb(add9), then Fm9 – G7(b9) – Cm9 – G7(b9).
The four-note conductor chord for G7(b9) omits its fifth; piano and bass together
supply the full harmony. Other extended chords likewise use rootless keyboard
voicings, with the root in the bass.

The form is introduction, verse, refrain, bridge, extended final refrain and a
piano/pad outro resolving to E-flat. The melody has longer notes and larger gaps
than Paper Lantern, leaving space for the koto and delay.

## LOOM arrangement

Each four-bar part is a 64-step pattern; paired parts form eight-bar phrases.
T1 is the main kit, T2 bass, T3 keys, T4 the lead, T5 pad, T6 answering instrument,
T7 chimes and T8 percussion. Twelve scenes select parts and mutes. The conductor
changes harmony every bar and guides the two ornament tracks. The lead and keys
are written independently so passing notes, altered dominants and voicings stay
deliberate.

The generator was `make_melodic_pair.py` (in git until 2026-11-25, its scores' record); it is `melodic_pair.py` now,
with the same arrangement.

## Reproduce

From the repository root, with the current host simulator built:

```sh
python3 tools/demos/melodic_pair.py --check
tools/demos/render.sh paper_lantern slow_tide
```

The 2026-11-05 runs below loaded the demo sample bank this pair was written for; they are the record of those
versions, not of today's.

## Validation, 2026-11-05

Both scores and fresh-process backup restores played through and stopped. Each
restored project dump exactly matched its source. No overload guard trips or
look-ahead queue overflows occurred. Both peaked at 9 synth voices and 5 drum
voices in the simulator. Modelled load peaked at 70% for Paper Lantern and 78%
for Slow Tide; these are not hardware CPU measurements.

Mixdown checks found no clipped samples and no gaps of 250 ms or longer:

| Mix | Peak | Integrated loudness |
| --- | --- | --- |
| Paper Lantern | -3.3 dBFS | -18.6 LUFS |
| Slow Tide | -3.7 dBFS | -17.4 LUFS |

Device projects/presets (and the bank, then a separate upload) were backed up before transfer. Slots 5 and
6 were confirmed musically empty. Only their objects changed (30–32 and 37–39);
the other six slots, including Rain Window, and user presets were preserved
byte-for-byte. Device preferences were retained. Existing factory samples were
sufficient, so the sample bank was not written. The device readback exactly
matched the validated merged update. Full hardware playthroughs have not been
measured.

Local listening previews:

- `build/demos/paper_lantern/Paper_Lantern.m4a`
- `build/demos/slow_tide/Slow_Tide.m4a`

Device backup, merge, readback and verification evidence is under
`build/demos/melodic_pair/`.
