# SPDX-License-Identifier: MPL-2.0
"""bass's preset (the instruments, 2026-11-17, the upright bass): the second region instrument, at identity 3 -- VSCO
2 CE's solo contrabass pizzicato as tools/hybrid_cal.py --set bass measured it (tools/instruments.py's roots 30, 34, 38,
40, 49, 52; tools/hybrid/bass/{bass.rec,bass.atk}). E1 is the set (2 = bass; 0 is the builtin piano, 1 guitar), and the
role gives a bass track the octave a bass is played in (octave -2: F3 .. G5 on the FM-1's middle keys is around C2).

The knobs at 64: tone, decay and the damper as measured. No track filter ("dynamic": none on a synth track: the engine
holds the body), dry; the amp envelope opens at once and holds while the key is down -- the engine's own tail is the
decay -- and releases at 10 s, so a released string keeps its damper's fall (E4 the pedal: 127 = none). x = (stretch,
motion, width, hammer): stretch, motion and the hammer are the piano's own 64, where each is neutral (1.0: the record's own
inharmonicity, the beating its fit found, the attack the recording gives), and width is 40 -- 31 % of the keyboard's
spread, the piano's listening number.

A pluck joins earlier than a piano's bass (the analyser's crossfade is at least 2.5 periods of the root, 54 ms at
F#1 and 15 ms at E3, so the set's zones are 114/103/94/90/80/80 ms, the 80 ms floor binding above E2) and dies faster;
that is the calibration's, not a knob's. The preset is a sound, not a promise: a listening round that asks for a second
one (an arco, or a muted colour) adds a recipe here."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("bass", "bass", "felt", knobs={"set": 2, "tone": 64, "decay": 64, "damper": 64},
  volume=100, amp=(0, 64, 127, 127), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 40, 64))
