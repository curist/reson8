# SPDX-License-Identifier: MPL-2.0
"""trumpet's preset, "trumpet" (the held instruments, 2026-11-19): the second held set, at identity 5 -- VSCO 2 CE's
trumpet, sustained straight (sus) for its six roots 53, 60, 63, 67, 70, 74 and with vibrato (susvib) for their motion,
as tools/hybrid_cal.py --set trumpet measured it (tools/hybrid/trumpet/{trumpet.rec,trumpet.atk}); F3's vibrato is
written at half its take's depth (the row's motion depth {53: 0.5}: the take's ~36 cents, "a bit too much" in the
first round, half preferred in the second). E1 is the set (4 = trumpet; 0 is the builtin piano, 1 guitar, 2 bass,
3 flute); the role is brass, at the keys' own octave.

Tone and decay at 64, as the flute's. A held set's partials never decay, so the amp envelope opens at once, holds at full
sustain and releases at 96 with the damper at 100, together about 0.5 s to -60 dB (81 and 64, about 0.19 s, sounded cut off). No track
filter, dry. x = (rate, motion, width, hammer) = (64, 64, 0, 64): rate 64 is the recording's own
vibrato rate (2^((X1 - 64) / 64) of it, a held set's X1), motion 64 its own depth (the first round preferred it to 0 at
G4, either at D5; at F3 straight was "too flat"), width 0, the hammer neutral. The recorded attack is 120 ms a zone; the computed tail takes over from there."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("trumpet", "brass", "felt", knobs={"set": 4, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(0, 64, 127, 96), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 0, 64), second="lead")
