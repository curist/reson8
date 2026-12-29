# SPDX-License-Identifier: MPL-2.0
"""steel's preset, "steel" (the hybrid's curation, 2026-12-09): a keyed
region set at identity 9 -- Meta Open Sound's steel guitar, the medium layer and E2 from the hard one, six roots 40, 48, 55, 62, 69, 79, a 70 ms attack, as
tools/hybrid_cal.py --set steel measured it (tools/hybrid/steel/{steel.rec,steel.atk}). E1 is the set (8 = steel).

nylon's shape (tools/presets/guitar.py): tone and decay at 64, no track filter, dry; the amp envelope opens at once and holds
while the key is down -- the engine's own tail is the decay -- and its damper ends a released note, at 100 in about
0.75 s (at the measured 64 it sounded cut off). x = (stretch,
pick, width, hammer) = (64, 64, 40, 64). The rounds heard the set at these knobs but the damper, then 64."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("steel", "pluck", "felt", knobs={"set": 8, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
