# SPDX-License-Identifier: MPL-2.0
"""harp's preset, "harp" (the hybrid's curation, 2026-12-09): a keyed
region set at identity 8 -- VSCO 2 CE's harp, mf, six roots 41, 52, 62, 72, 83, 93, a 70 ms attack, as
tools/hybrid_cal.py --set harp measured it (tools/hybrid/harp/{harp.rec,harp.atk}). E1 is the set (7 = harp).

nylon's shape (tools/presets/guitar.py): tone and decay at 64, no track filter, dry; the amp envelope opens at once and holds
while the key is down -- the engine's own tail is the decay -- and its damper ends a released note, at 122 only in
about 2.5 s: a harp has no dampers, its strings ring until a hand stops them. x = (stretch,
motion, width, hammer) = (64, 64, 40, 64). The rounds heard the set at these knobs but the damper, then 64."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("harp", "pluck", "felt", knobs={"set": 7, "tone": 64, "decay": 64, "damper": 122},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
