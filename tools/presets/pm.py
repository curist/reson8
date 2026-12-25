# SPDX-License-Identifier: MPL-2.0
"""PM's presets (EG_PM, app/dsp/pm.h): round 1's frozen patches (record
docs/reson8/30-engine-spikes-round-1.md), twelve since the owner dropped `flute` (2026-11-19: the name is the hybrid's
held flute's now), with the values the bake-off rendered them at -- the hybrid's defaults plus
each patch's own bytes, on the shipped rung pm/int. tests/host/engines_match.py renders every one against its frozen
patch and requires the two equal bit for bit, so a value here is the patch's, not a taste: a retune is a new round.

knobs: bright (the index), ratio (one of 0.5 1 2 3 3.5 4 5 7, stored as its index), edge (the modulator's feedback),
fall (the index's fall; 0 holds it). x = (floor, keyscale, -, -): the fallen index's floor and the index's fall with the
note above C3 (64, the spike's default, on every patch); X3 and X4 reserved at 0. e-piano first: PM's sound in a new
project."""
from lib import P

P('e-piano', 'keys', 'pm', knobs={"bright": 64, "ratio": 1, "edge": 73, "fm decay": 82}, mode='poly', volume=100, amp=(0, 105, 35, 104), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=None, x=(45, 64, 0, 0))
P('e-bass', 'bass', 'pm', knobs={"bright": 64, "ratio": 0.5, "edge": 127, "fm decay": 64}, mode='mono', volume=100, amp=(0, 70, 90, 40), fenv=(0, 50, 40, 40), filter=('lp24', 100, 20, 70, 64), lfo=None, char=None, x=(64, 64, 0, 0))
P('bell', 'bell', 'pm', knobs={"bright": 84, "ratio": 3.5, "edge": 64, "fm decay": 104}, mode='poly', volume=100, amp=(0, 100, 60, 80), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=None, x=(0, 64, 0, 0))
P('mallet', 'bell', 'pm', knobs={"bright": 80, "ratio": 4, "edge": 0, "fm decay": 39}, mode='poly', volume=100, amp=(0, 95, 0, 80), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=None, x=(0, 64, 0, 0))
P('clav', 'keys', 'pm', knobs={"bright": 85, "ratio": 1, "edge": 110, "fm decay": 55}, mode='poly', volume=127, amp=(0, 70, 30, 30), fenv=(0, 60, 0, 40), filter=('hp12', 30, 20, 64, 64), lfo=None, char=None, x=(55, 64, 0, 0))
# organ's vibrato is a sine from the start of the note, for the rotor: round 1's patch had the fade at 0, a three-second
# fade in, and the shape unset, a saw
P('organ', 'keys', 'pm', knobs={"bright": 40, "ratio": 3, "edge": 20, "fm decay": 0}, mode='poly', volume=100, amp=(5, 64, 127, 30), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=('wobble', 90, 70, 64, 64, 0), char=None, x=(127, 64, 0, 0))
P('dusty keys', 'keys', 'pm', knobs={"bright": 64, "ratio": 1, "edge": 73, "fm decay": 82}, mode='poly', volume=100, amp=(0, 105, 35, 104), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=('tape', 70, 60, 100), x=(45, 64, 0, 0))
P('digital', 'pluck', 'pm', knobs={"bright": 100, "ratio": 1, "edge": 127, "fm decay": 72}, mode='poly', volume=100, amp=(0, 70, 60, 40), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=None, x=(60, 64, 0, 0))
P('pm pluck', 'pluck', 'pm', knobs={"bright": 74, "ratio": 3, "edge": 64, "fm decay": 61}, mode='poly', volume=100, amp=(0, 80, 10, 60), fenv=(0, 60, 0, 40), filter=('lp24', 110, 20, 64, 64), lfo=None, char=None, x=(38, 64, 0, 0))
P('pm pad', 'pad', 'pm', knobs={"bright": 38, "ratio": 2, "edge": 64, "fm decay": 0}, mode='poly', volume=100, amp=(80, 80, 127, 90), fenv=(0, 60, 0, 40), filter=('lp24', 90, 20, 64, 64), lfo=None, char=None, x=(127, 64, 0, 0))
P('pm lead', 'lead', 'pm', knobs={"bright": 89, "ratio": 2, "edge": 122, "fm decay": 64}, mode='mono', volume=100, amp=(0, 60, 100, 40), fenv=(0, 60, 0, 40), filter=('lp12', 100, 40, 64, 64), lfo=('wobble', 3, 72, 64, 60, 1), char=None, x=(64, 64, 0, 0))
P('pm brass', 'brass', 'pm', knobs={"bright": 64, "ratio": 1, "edge": 127, "fm decay": 64}, mode='poly', volume=100, amp=(20, 70, 100, 50), fenv=(40, 70, 60, 40), filter=('lp24', 90, 20, 90, 64), lfo=None, char=None, x=(64, 64, 0, 0))
