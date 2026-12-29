# SPDX-License-Identifier: MPL-2.0
"""felt's preset (spec §8, 2026-11-12): the hybrid piano, one sound, the VCSL Kawai grand as tools/hybrid_cal.py measured
it. Tone, decay and the hammer at 64, as measured (E1 is the set, 0 = piano); the damper at 100, softer than the
measured 64: a released C4 is 60 dB down in 0.77 s, not 0.36, so it does not sound cut off. No track filter ("dynamic":
none on a synth track: the engine holds the body), dry; LOOM's amp envelope opens at once and holds while the key is down
(the engine's own tail is what decays) and releases at 10 s, so a released key keeps its damper's fall (E4, the pedal:
127 = none). x = (stretch, motion, width, hammer).

width 40 is 31 % of the keyboard's spread (0 = every key centred, 127 = its whole spread, centred on C4, §8): A0 and C8
sit at -0.26 and +0.32 of the pan range, so the image is mild, about +-3 dB at the ends of the C1 .. C7 this is played
across. It is a listening number (nothing depends on it): the owner's call on headphones, Task 7."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("grand", "keys", "felt", knobs={"set": 0, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
