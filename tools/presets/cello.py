# SPDX-License-Identifier: MPL-2.0
"""cello's preset, "cello": the fourth held set, at identity 10 (E1 9) -- Karoryfer x bigcat cello (CC0), sustained arco,
the mp layer (C4 the p), for its six roots 39, 48, 54, 60, 66, 72, as tools/hybrid_cal.py --set cello measured it
(tools/hybrid/cello/{cello.rec,cello.atk}). The role is strings, and lead second, as
the violin's; an octave down: the FM-1's middle keys play F2 to G4, the
instrument's own range, and OCT- reaches its open C.

Tone and decay at 64, as the violin's. Its amp envelope opens at 40, sooner than the violin's 70: this bow speaks within 60 ms
and has no scrape to hide. The release and the damper are the violin's, 96 and 100, about 0.5 s. Motion 64 is a borrowed vibrato of 9 to 14 cents."""
from lib import P

P("cello", "strings", "felt", knobs={"set": 9, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(40, 64, 127, 96), fenv=(0, 64, 0, 40), filter=("dynamic", 127, 0, 64, 64), x=(64, 64, 0, 64),
  octave=-1, second="lead")
