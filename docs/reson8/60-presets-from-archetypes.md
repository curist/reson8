<!-- SPDX-License-Identifier: MPL-2.0 -->
# 60 — Presets from archetypes: tartan's lofi stab, and a plan for more presets

**Status: a record and a plan, 2026-12-01; nothing in the firmware changed.** Three listening rounds compared upstream
LOOM's tartan `lofi stab` with our presets, then with h1 patches built from its values, then with pulse and pm.
Upstream's way of making presets was read. The owner wants more presets made the same way, **curated only once the h1 ports
are done** (KOI, HAUNT, ORBIT, URCHIN: the roadmap's 3a), so that every engine we will ship is in the list.

## Why more presets

Scrolling PRESETS on the unit is how a song often starts: a sound suggests what to make, where turning knobs does
not. Today the list is thin in places, both when looking for a sound and for a genre. The aim is
a list where each step of the scroll is a different idea, not a longer list.

## What was heard

The phrase was the stab role's rhythm (`tools/preset_scripts.c` `PH_KEYS`) as Cm7 Cm7 Cm7 B♭m7 B♭m7 Cm7, track 2
of a new project with the brain off (`param 2 brain 0`: a new project's C major otherwise snaps E♭ to D). Each side
was rendered through its own firmware's host build, default sends and master. Upstream was built at `b1104344` with
base `0a31f39f`. Tartan got the roots only, because it builds the min7 itself; ours got the four notes. Pairs were
matched in loudness by `tools/round_page.py`. Distances are `tools/preset_distance.py`'s on those renders. For scale,
our 104 presets sit a median **5.9** from their nearest neighbour (10 % under 2.9, 90 % under 9.3).

**Round 1, tartan against our nearest presets** (all marked different, control correct):

| Ours | Distance | Kept |
|---|---|---|
| frames `digi pluck` | 9.1 | tartan |
| frames `grit stab` | 9.4 | tartan |
| frames `octave keys` | 11.2 | both |
| frames `throat stab` | 11.4 | tartan |
| pulse `pulse stab` | 17.8 | both |

Tartan's stab is farther from anything we ship than most of our presets are from each other, and the owner preferred it
to all three of our stabs.

**Round 2, tartan against h1 patches using its values** (all marked different and both kept, control correct). The
owner heard candidates 1 and 2 as "quite close to the lo-fi stab":

| Candidate | Distance |
|---|---|
| 1. TIDE SUN, filter envelope 80 | **3.3** |
| 2. TIDE SUN, tartan's values as they are (envelope 88) | 4.1 |
| 3. TIDE SUN, DRIFT 30 | 4.8 |
| 4. TIDE MOON (its sub) | 7.1 |

Candidate 1 is SUN with DRIFT 0 and SURGE 0, GLOW and HALO at their defaults (so the track filter is the filter), lp12
at cutoff 39 (~320 Hz), resonance 0, filter envelope 80 with (A 0, D 70, S 0, R 50), key tracking 64, amp
(0, 95, 0, 95), sends (0, 18). It is 9.2 from every preset we ship, so it would be a new sound in the list, not a twin.
These are upstream's tartan preset values (`tools/presets/tartan.py`, Chordism's patch converted) carried over to our
knobs: the track pages share LOOM's scales. TURBO's CRUISE with the same envelope came out brighter and farther away
(12.4–12.7).

**Round 3, pulse and pm against tartan, side by side** (labelled, not blind). The same phrase, with
tartan's track values (amp, filter envelope, key tracking, sends) on each engine; a grid of each engine's knobs and
the cutoff (30–45) and filter envelope (80–88) was rendered and its nearest to tartan heard:

| Candidate | To tartan | Nearest of ours | Heard |
|---|---|---|---|
| A. pulse, X4 saw 127, width 0, cutoff 33, filter envelope 88 | **3.07** | 8.5 (frames `grit stab`) | holds up |
| B. TIDE SUN, round 2's candidate 1 | 3.31 | 8.9 (frames `grit stab`) | the later chords lower |
| C. pm, ratio 1, bright 90, edge 127, fall 0, floor 127, cutoff 33, filter envelope 80 | 5.09 | 11.2 (frames `digi pluck`) | pretty good, a different variant |

Pulse's X4 morphs its oscillator to a saw, tartan's own wave, and the stab is the track's lp12 and filter envelope on
it. PM at ratio 1 with feedback is only near a saw and brighter (spectral centroid 0.43 against tartan's 0.36); a
falling index came out farther (5.6 and up), its sweep doing what the filter envelope does on tartan. Pulse with no saw
(a square, width 56) came out at 3.8–7.5.

SUN's later chords are the drop the owner heard. Each hit's first 80 ms against the first hit's: tartan and the pulse
stay within 0.5 dB, SUN's fifth and sixth hits are −4.7 and −5.7 dB. TIDE's voice is three detuned saws whose phases
run free across notes (`app/dsp/h1/tide.c` `tide_note`, `tide_loop`), and DRIFT 0 still leaves 0.03 semitones up and
0.024 down (`tide_block`): about 0.4 Hz of beating at C4. With the cutoff at ~320 Hz mostly the fundamentals are left,
so the beat is heard as level, and it comes and goes with the pitch and the time held, rather than falling. It is
TIDE's slow swell, the pad's own character, and h1's sound under the reference gate: not something a preset can remove.

**All three are candidates** for the curation. A and B are 1.6 apart, under the twin gate's 3.0,
so at most one of the two can join the list; C is 5.2 from A and 4.7 from B. **None made a preset** (owner,
2026-12-01: wait for the curation).

## How upstream makes presets

Upstream has 176 factory presets now. They had about 93 until 2026-11-20 and about 169 by 2026-11-24, almost all
arriving with the new engines and pages of 11-22/23 (tartan 16, lace and velvet 22, tulle 9, knit's pages 12, rayon's
Ops page 7, a dance set). Since then, seven came with the mod envelopes (`4c43de6`). Their process:

1. **Recipes first.** `docs/superpowers/presets-archetypes.md` lists the classic sounds, the one gesture that gives
   each away and a recipe with its sources, then which engine plays which classic. Each engine's set is spread across
   the roles and, within a role, across envelope, spectrum, movement and space. Tartan's sixteen are Chordism's own
   patches, converted.
2. **Gates.** `tools/preset_check.py` checks each role render for 2–6 kHz rasp, 40–150 Hz boom, level, peak, and
   **twin**: under 3.0 from the nearest preset fails. Its limits came from one set of A/B renders their author heard.
3. **The ear, informally.** Their user's remarks arrive in commit messages and are fixed (jacquard's tables after "the
   A/B of all eleven presets sound identical"; cane's pluck losing its attack). No blind rounds.

We inherited the same render, distance and gate tools. On top of them, every preset of ours has been through the
owner's blind rounds.

## The plan (after the h1 ports)

1. **Our archetypes note.** Classics and their gestures as upstream's note has them, mapped to *our* engines: felt,
   pm, pulse, lofi, frames, and each h1 instrument (TIDE, KNOT, PIP, LAVA, TURBO, then KOI, HAUNT, ORBIT, URCHIN).
   It lists what we can't play (a gap list, as upstream's).
2. **The gaps in our list.** Per role and genre, which archetypes have no preset yet. The scroll is what is being
   fixed, so the gaps come before the recipes.
3. **Recipes to presets.** Each one is written from its recipe in `tools/presets/*.py`, through the preset gate
   (twin ≥ 3.0 against the whole list) and the load at 320 MHz.
4. **A check of the method.** Write the "lofi chord stab" recipe from the note alone, without looking at candidate 1,
   and render it on the phrase above. If it lands near tartan's render (the candidates are 3.1–5.1 from it), recipes produce
   sounds like the one that was heard. If it lands far away, the note is missing what made the stab.

**Open (the owner's):** how the ear comes in for a batch: a blind round per preset as now, or recipes and gates
deciding with the owner's remarks after, as upstream does, or something between.
