<!-- SPDX-License-Identifier: MPL-2.0 -->
# Open work

What is known to be wrong, and what could come next. A finished item is removed.

## Known problems

- **Two power cuts in a row can cost the patterns.** If a save is cut off (or fails), the project still loads from the previous copies. If the next
  save of that project is cut off too, the settings can survive without the patterns, however full the store is: each object keeps two copies,
  and the interrupted saves can use both. A fix has to keep the copies the last whole save describes, and find them at load.
- **NO MEMORY with enough memory free.** The delay and reverb share a pool in blocks, and a longer delay needs its blocks in a row. Nothing moves
  the effect in between.
- **A MIDI song position inside a bar.** The next bar line comes a whole bar after the start, not after what is left of the bar.
- **A lock on a second-page knob can come back as another value.** When a track's LFO aims at the filter, the envelopes or the voice, a
  step's lock that aims it at one of the engine's last knobs is cut at a load to the range the track's own target has.
- **A user kit keeps only part of Insert 1.** The effect's mode, third knob and extras load at their defaults.

## Next

- **Heavy songs.** The heaviest demo, Halation, has blocks close to 100 %. The output ring covers them, so nothing drops out. Notes starting, drums, the
  sequencer and the effects all land in the same block there. A track whose voices both cores made costs one to four points more in the block, once
  the two halves are joined.
- **Tails for pm and h1.** Their released notes stay in the 16 voices. Long Exposure is where it shows: its stabs, `dusty keys`, are pm through tape,
  and 366 of their tails are cut, 67 of them above -40 dB. That tail would need the tape in it, and the application has about 3.8 KB of flash left.
- **`string box` and `glow chord`** cost about 20 points for eight notes, against about 15 for `supersaw`. Their LFOs are not the reason: `ensemble` has
  one too, and is cheaper than either.
- **Quad I/O flash reads on the newer flash part** (`B36014`). It stays in the slower mode until an FM-1 with one has been through
  `tools/flash_quad_stress.py`.
- **LOOP BAR on Steps**, from LOOM-8: repeat one bar while it is edited.
- **Resting the cores when idle.** Measure the current first ([performance](performance.md#idle)).
- **Screen brightness** as a setting. The platform can already dim the panel.
- **More room.** `cache_ram_ways` in `app/fm1.toml` would turn 24 KB of cache into RAM; it needs a long test with saves during playback. The flash
  map's next sector for the application would come from the project store, which has 38.
