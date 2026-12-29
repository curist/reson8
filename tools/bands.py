# SPDX-License-Identifier: MPL-2.0
"""A new project's bands. NEW PROJECT opens as one of the drawn ones, never the same one twice in a row; an FM-1 with
nothing saved, and a load that is refused, open as the first. Names, not indices: tools/gen_bands.py resolves them and
refuses a typo.

B(name, kit, tracks, mix, drawn): kit a factory kit's name as the SELECT list shows it ("Loom", then
tools/gen_kits.py's); tracks the seven presets of T2..T8 by name (tools/presets/), repeats allowed; mix {"T1".."T8":
{level, pan, send1, send2}}, 0..127, only what differs from the new project's own (a level left out stays the default, a
send the preset's; T1, the kit, has no track sends). drawn=False: the simulator's alone.

tools/render_bands.py plays each and says how loud its parts are."""

# RESON-8's own: recorded players round a sung pad, and h1's glass on top
B("reson", kit="Linen",
  tracks=["grand", "bass", "nylon", "far choir", "cello", "flute", "cut glass"],
  mix={"T2": dict(level=102, pan=58, send1=0, send2=34),
       "T3": dict(level=119, send1=0, send2=6),
       "T4": dict(level=93, pan=44, send1=14, send2=34),
       "T5": dict(level=73, send1=0, send2=96),
       "T6": dict(level=100, pan=78, send1=8, send2=48),
       "T7": dict(level=93, pan=54, send1=20, send2=54),
       "T8": dict(level=117, pan=90, send1=26, send2=56)})
# late: a house band after midnight
B("late", kit="Denim",
  tracks=["ep200", "e-bass", "deep chord", "aah pad", "trumpet", "vox stab", "marimba"],
  mix={"T2": dict(level=94, pan=54, send1=6, send2=26),
       "T3": dict(level=113, send1=0, send2=0),
       "T4": dict(level=91, pan=78),
       "T5": dict(level=86, send1=0, send2=46),
       "T6": dict(level=118, pan=58, send1=30, send2=50),
       "T7": dict(level=127, pan=84, send1=24, send2=34),
       "T8": dict(level=108, pan=40, send1=34, send2=40)})
# drift: slow and wide, a piano in the middle of it
B("drift", kit="Sequin",
  tracks=["grand", "abyss", "sun", "far choir", "theremin", "koi rain", "pure"],
  mix={"T1": dict(level=93),
       "T2": dict(level=102, pan=50, send1=30, send2=58),
       "T3": dict(level=113, send1=0, send2=20),
       "T4": dict(level=68, pan=72, send1=12, send2=62),
       "T5": dict(level=69, pan=58, send1=0, send2=100),
       "T6": dict(level=84, pan=66, send1=30, send2=60),
       "T7": dict(level=76, pan=32, send1=40, send2=72),
       "T8": dict(level=82, pan=94, send1=44, send2=68)})
# porch: strings and wood
B("porch", kit="Burlap",
  tracks=["steel", "bass", "ep200", "ensemble", "violin", "hum lead", "kalimba"],
  mix={"T2": dict(level=108, pan=46, send1=0, send2=28),
       "T3": dict(level=126, send1=0, send2=4),
       "T4": dict(level=82, pan=80, send1=0, send2=26),
       "T5": dict(level=76, send1=0, send2=50),
       "T6": dict(level=97, pan=72, send1=12, send2=46),
       "T7": dict(level=97, pan=58, send1=16, send2=36),
       "T8": dict(level=100, pan=34, send1=30, send2=44)})
# arcade: bright, square and quick
B("arcade", kit="Wire",
  tracks=["harp", "pulse bass", "rave chord", "octave pad", "supersaw", "arp 8bit", "tin bell"],
  mix={"T2": dict(level=122, pan=50, send1=24, send2=36),
       "T3": dict(level=90, send1=0, send2=0),
       "T4": dict(level=94, pan=76),
       "T5": dict(level=76, send1=0, send2=45),
       "T6": dict(level=92, pan=60, send1=24, send2=28),
       "T7": dict(level=80, pan=40, send1=30, send2=16),
       "T8": dict(level=112, pan=90, send1=30, send2=40)})
# dusk: nylon and Rhodes, two voices
B("dusk", kit="Velvet",
  tracks=["nylon", "undertone", "dusty keys", "moon", "alto", "soul chop", "glass"],
  mix={"T2": dict(level=109, pan=48, send1=10, send2=34),
       "T3": dict(level=89, send1=0, send2=4),
       "T4": dict(level=84, pan=80, send1=14, send2=28),
       "T5": dict(level=83, send1=14, send2=58),
       "T6": dict(level=94, pan=60, send1=26, send2=44),
       "T7": dict(level=112, pan=38, send1=28, send2=32),
       "T8": dict(level=99, pan=92, send1=30, send2=52)})

# The bands before these. The demo songs and the tests start from them by name, so they stay as they were
B("parlour", kit="Linen", drawn=False, tracks=["grand", "bass", "nylon", "flute", "pm pad", "mallet", "organ"])
B("keys", kit="Loom", drawn=False, tracks=["grand", "e-bass", "e-piano", "pm pad", "pm lead", "bell", "clav"])
B("strings", kit="Burlap", drawn=False, tracks=["nylon", "bass", "grand", "reed", "pm pad", "pm pluck", "mallet"])
B("chip", kit="Wire", drawn=False,
  tracks=["grand", "pulse bass", "pulse ld", "pulse lead", "pulse brass", "pulse pluck", "digital"])
B("dusty", kit="Velvet", drawn=False, tracks=["nylon", "e-bass", "dusty keys", "pm pad", "flute", "bell", "organ"])
