# SPDX-License-Identifier: MPL-2.0
"""A new project's bands (docs/superpowers/specs/2026-11-18-new-project-bands-design.md): NEW PROJECT opens as one of
these, drawn at random, never the same one twice in a row. T1 a factory kit, T2 a hybrid preset (T3 one too in some),
repeats of a preset or engine allowed. Names, not indices: tools/gen_bands.py resolves them and refuses a typo.

B(name, kit, tracks, mix): kit a factory kit's name as the SELECT list shows it ("Loom", then tools/gen_kits.py's);
tracks the seven presets of T2..T8 by name (tools/presets/); mix {"T1".."T8": {level, pan, send1, send2}}, 0..127, only
what differs from the new project's own (a level left out stays the default, a send the preset's; T1, the kit, has no
track sends).

The listening round edits this file: the sets are the owner's ear's, not the build's."""

B("parlour", kit="Linen", tracks=["grand", "bass", "nylon", "flute", "pm pad", "mallet", "organ"])
B("keys", kit="Loom", tracks=["grand", "e-bass", "e-piano", "pm pad", "pm lead", "bell", "clav"])
B("strings", kit="Burlap", tracks=["nylon", "bass", "grand", "reed", "pm pad", "pm pluck", "mallet"])
B("chip", kit="Wire", tracks=["grand", "pulse bass", "pulse ld", "pulse lead", "pulse brass", "pulse pluck", "digital"])
B("dusty", kit="Velvet", tracks=["nylon", "e-bass", "dusty keys", "pm pad", "flute", "bell", "organ"])
