# SPDX-License-Identifier: MPL-2.0
"""Strings beside "violin": two sections and a low one, on the oscillators. All are poly, as "violin" is,
and speak on a line and on a held chord. The low one is thinned at the bottom, so it stays out of the bass's way."""
from lib import P

# A section: three detuned saws a note, the filter opening with the bow, its cutoff wandering up to 0.7 octave
# above that.
P("ensemble", "strings", "pulse", knobs=dict(width=30, detune=64, voices=3, spread=70), volume=88,
  amp=(72, 90, 118, 88), fenv=(70, 90, 90, 88), filter=("lp12", 74, 6, 74, 76), sends=(0, 44),
  lfo=("drift", 50, 10, "filter free", 0, 64), x=(0, 0, 0, 127), genres=("synthpop", "ambient"), second="pad")
# The string machine: the octave above in every key, a quicker attack, a slow sine on the pulse width (heard a little:
# the wave is mostly saw), the stack's detune for its chorus, a little tape.
P("string box", "strings", "pulse", knobs=dict(width=40, detune=46, voices=3, spread=60), volume=105,
  amp=(52, 64, 127, 84), filter=("lp12", 88, 0, 64, 70), sends=(0, 40), lfo=("wave", 68, 74, "synth free", 0, 1),
  char=("tape", 40, 60, 100), x=(37, 0, 0, 90), genres=("disco", "synthpop"))
# A low section: TIDE's SUN an octave down through a band that opens slowly, its surge nearly still.
P("low strings", "strings", "h1", knobs=dict(glow=70, halo=32, drift=50, surge=10), volume=127,
  amp=(70, 100, 120, 92), fenv=(74, 90, 80, 90), filter=("bp12", 52, 10, 80, 60), sends=(0, 40), x=(0, 1, 0, 0),
  octave=-1, genres=("ambient", "synthwave"))
