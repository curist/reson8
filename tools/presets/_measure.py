# SPDX-License-Identifier: MPL-2.0
"""The fullest pad (the pulse pad's spec §6.3): a measurement patch, never a factory preset. tools/gen_presets.py loads
this file only in an XY_PADMAX=1 build (its own build id, tools/gen_build.py), and last, so every factory preset keeps
its index. Every option that costs, at its most expensive: unison 7, spread, osc 2 +7, osc 3 +12, ring, saw; lp24 with
its envelope moving; a send (the settled loop's sends-off condition fails, as a real pad's would); a long release, so
tools/measure_load.sh's `sixteen` re-strikes overlap as a pad's would. X: osc 2 byte 32 (+7), osc 3 byte 37 (+12),
ring 64, saw 64."""
from lib import P

P('pad max', 'pad', 'pulse', knobs={"width": 0, "detune": 64, "voices": 7, "spread": 127}, mode='poly', volume=100,
  amp=(40, 64, 100, 80), fenv=(20, 60, 60, 60), filter=('lp24', 90, 20, 70, 64), sends=(40, 0), lfo=None, char=None,
  x=(32, 37, 64, 64))
# unison 7 alone, mono (the plan's Task 2 device step): reed's sound at seven voices, detune 48, no spread, no X page
P('pad7 mono', 'pad', 'pulse', knobs={"width": 0, "detune": 48, "voices": 7, "spread": 0}, mode='poly', volume=100,
  amp=(30, 64, 120, 50), fenv=(0, 60, 0, 40), filter=('lp12', 70, 20, 64, 64), lfo=('wobble', 3, 70, 64, 60, 1),
  char=None, x=(0, 0, 0, 0))
# the smaller fullest pad (after pad max failed sixteen): a stereo supersaw — unison 7, spread 127,
# saw 127, lp24 moving, a send, the long release; no osc 2 / 3, no ring
P('pad super', 'pad', 'pulse', knobs={"width": 0, "detune": 64, "voices": 7, "spread": 127}, mode='poly', volume=100,
  amp=(40, 64, 100, 80), fenv=(20, 60, 60, 60), filter=('lp24', 90, 20, 70, 64), sends=(40, 0), lfo=None, char=None,
  x=(0, 0, 0, 127))
