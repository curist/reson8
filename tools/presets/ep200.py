# SPDX-License-Identifier: MPL-2.0
"""ep200's preset, "ep200" (the hybrid's curation, 2026-12-09): a keyed
region set at identity 7 -- Greg Sullivan's Wurlitzer EP200, the forte layer (CC BY 3.0, credited in LICENSING.md), six roots 36, 47, 56, 68, 79, 92, a 70 ms attack, as
tools/hybrid_cal.py --set ep200 measured it (tools/hybrid/ep200/{ep200.rec,ep200.atk}). E1 is the set (6 = ep200).

nylon's shape (tools/presets/guitar.py): tone and decay at 64, no track filter, dry; the amp envelope opens at once and holds
while the key is down -- the engine's own tail is the decay -- and its damper ends a released note, at 100 in about
0.75 s (at the measured 64 it sounded cut off). x = (stretch,
motion, width, hammer) = (64, 64, 40, 64). The rounds heard the set at these knobs but the damper, then 64."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("ep200", "keys", "felt", knobs={"set": 6, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
