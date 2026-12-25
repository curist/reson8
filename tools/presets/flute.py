# SPDX-License-Identifier: MPL-2.0
"""flute's preset, "flute" (the held instruments, 2026-11-19; PM's "flute" was dropped by the owner the same day, so the
name is this one's): the first held set, at identity 4 -- VSCO 2 CE's flute, sustained without vibrato (susNV) for
its six roots 64, 69, 76, 88, 93, 96 and with vibrato (susvib) for their motion, as tools/hybrid_cal.py --set flute
measured it (tools/hybrid/flute/{flute.rec,flute.atk}). E1 is the set (3 = flute; 0 is the builtin piano, 1 guitar, 2
bass); the role is a lead, at the keys' own octave.

The knobs at 64: tone, decay and the damper as on the other sets. A held set's partials never decay (their last rate
is 0), so the note holds while the key is down and only the release ends it: the amp envelope opens at once, holds at
full sustain, and releases at 81: 0.001 x 2^(13.2877 x 81 / 127), about 355 ms to -60 dB, the spike's T60 of 0.35 s
that every spike round and both flute rounds released with (design §4); the plan's default 40 is about 18 ms, which
the owner heard as wrong. No track filter, dry. x = (rate, motion, width, hammer) = (64, 64, 0, 64): rate 64 is the recording's
own vibrato rate (2^((X1 - 64) / 64) of it, a held set's X1), motion 64 its own depth (the first round preferred it
to 0 and to 127), width 0, the hammer neutral.

The recorded attack is 120 ms a zone (the second round: no difference in three of four rows between 240, 120 and 100
ms, 120 preferred on the phrase); the computed tail takes over from there. The preset is a sound, not a promise: a
round that asks for another colour adds a recipe here."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("flute", "lead", "felt", knobs={"set": 3, "tone": 64, "decay": 64, "damper": 64},
  volume=100, amp=(0, 64, 127, 81), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 0, 64))
