# SPDX-License-Identifier: MPL-2.0
"""guitar's preset (design 2026-11-17, the instruments in the region, §6.4): the first region instrument, at identity 2 --
FreePats' Spanish classical guitar as tools/hybrid_cal.py --set guitar measured it (tools/instruments.py's roots 40, 58,
76; tools/hybrid/guitar/{guitar.rec,guitar.atk}). E1 is the set (1 = guitar; 0 is the builtin piano).

Tone and decay at 64, as measured; the damper at 100, softer than the measured 64: a released C4 is 60 dB down in
0.64 s, not 0.32. No track filter ("dynamic": none on a synth track: the engine
holds the body), dry; the amp envelope opens at once and holds while the key is down -- the engine's own tail is the
decay -- and releases at 10 s, so a released string keeps its damper's fall (E4 the pedal: 127 = none). x = (stretch,
pick, width, hammer): width 40 is 31 % of the keyboard's spread, the piano's listening number.

A pluck joins earlier than a piano's bass (the analyser's fade is 2.5 periods of the root, 30 ms at E2, so the set's
zones are 90/80/80 ms) and dies faster; that is the calibration's, not a knob's. The preset is a sound, not a promise:
a listening round that asks for a second one (a muted or a strummed colour) adds a recipe here."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("nylon", "pluck", "felt", knobs={"set": 1, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
