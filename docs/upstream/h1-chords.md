<!-- SPDX-License-Identifier: MPL-2.0 -->
# H1 chord presets

The ten sounds at the end of [h1.py](../../tools/presets/h1.py) use existing H1
instruments. The reference was Charles Vestal's [fm1-loom at 81f24644015526bfcb0129998bab790eb89d9809](https://github.com/charlesvestal/fm1-loom/tree/81f24644015526bfcb0129998bab790eb89d9809).
Its `tools/presets/tartan.py` maps Chordism sounds to Loom. Its `app/dsp/synth.c`
defines the intervals in `TT_CHORD` and applies spread and rotation in `tt_prep`.
The common amp, filter and send settings were starting points for the H1 recipes.
[Record 60](../reson8/60-presets-from-archetypes.md) describes the earlier Sun Stab listening round.

Each patch loads as a polyphonic sound. The track keeps its player. For a Strum row,
set roll to 0 and play the root. For a Steps row, enter all the notes together.
Numbers in that column are semitones above the root. Turn Brain off to keep the intervals
as written. H1 plays a separate voice per note, so Tartan's per-tone stereo motion
and FM between chord tones are absent.

| Factory | Sound | Instrument | Tartan reference | Voicing |
|---|---|---|---|---|
| 87 | sun stab | TIDE Sun | Lo-fi Stab | Strum m7 |
| 140 | cut glass | URCHIN Glass | Glass Chime | Strum add9 |
| 100 | pinwheel | KNOT Box | Music Box | Strum maj7 |
| 88 | snap lead | TIDE Sun | Plucky Lead | Strum 7 |
| 141 | velvet keys | URCHIN Keys | Chord Keys | Strum maj7 |
| 123 | soft brass | TURBO Brass | Poly Brass | Steps 0 5 7 12 |
| 107 | pocket stab | PIP Pulse | Pulse Stab | Strum 7 |
| 142 | tin bell | URCHIN Bell | FM Bell | Steps 0 4 9 14 |
| 89 | sour pair | TIDE Comet | Acid Chord | Steps 0 5 |
| 90 | duck dive | TIDE Storm | Filter Run | Steps 0 3 7 12 |

Acid Chord uses only the first two oscillators and scales 7 by 51/64, giving a
fourth.

## Verification

The original 132 recipes keep their values; since 2026-12-23 the table groups h1's presets by instrument, so places moved. The new sounds add
520 bytes to run B. The six fallback sounds stay the same. The factory test
checks each new sound's name, instrument, algorithm and poly mode. The DSP
fingerprints add ten pairs and keep all earlier pairs.

The factory sound gate added no failures. In this revision the shell renderer
consumes `--roles` when choosing its output directory. To check the role phrases
as well, the compiled `preset_scripts` received `--roles --engine h1` directly.
The new sounds passed the level and spectral limits on those phrases too.
The chord recordings use the same 96 BPM root phrases as the Loom host renders.
