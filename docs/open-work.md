<!-- SPDX-License-Identifier: MPL-2.0 -->
# Open work

What is known to be wrong, and what could come next. A finished item is removed.

## Known problems

- **A power cut near the end of a save can cost the patterns.** When the store is nearly full, a save may reuse the sector that held the previous
  copy of a pattern object it has just rewritten. If the power goes before the save finishes, the settings survive and the patterns don't. The
  fix belongs in fm1-base's `storage.c`.
- **NO MEMORY with enough memory free.** The delay and reverb share a pool in blocks, and a longer delay needs its blocks in a row. Nothing moves
  the effect in between.
- **RANDOMIZE T2 TO T8 can lose parameter locks.** Its undo holds 26 of them over the seven tracks; with more, those the new sounds can't use don't
  come back.
- **A MIDI song position inside a bar.** The next bar line comes a whole bar after the start, not after what is left of the bar.
- **A user kit keeps only part of Insert 1.** The effect's mode, third knob and extras load at their defaults.
- **`tools/render_seq.c` doesn't build**, and some older songs in `tools/demos/` use commands and presets that are gone.

## Next

- **Heavy songs.** The heaviest demo, Halation, still has blocks a few points over 100 %. The output ring covers them, so nothing drops out. Notes starting, drums, the
  sequencer and the effects all land in the same block there. LFO voices on some `pulse` sounds also cost more than the simulator explains.
- **LOOP BAR on Steps**, from LOOM-8: repeat one bar while it is edited.
- **Two more h1 instruments**, ORBIT and HAUNT.
- **Resting the cores when idle.** Measure the current first ([performance](performance.md#idle)).
- **Screen brightness** as a setting. The platform can already dim the panel.
- **More room.** `cache_ram_ways` in `app/fm1.toml` would turn 24 KB of cache into RAM; it needs a long test with saves during playback. The flash
  map has about 15 KB more to give the application.
