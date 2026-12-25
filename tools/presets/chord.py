# SPDX-License-Identifier: MPL-2.0
"""Chord sounds: one key plays the whole chord, as "pip triad" does (that one runs through its notes; these sound them
together). The pulse's osc 2 and osc 3 hold the intervals: X1 and X2 are semitones + 25. A chord is one voice, so they
are cheap, and a line of single notes moves the chord in parallel. Do not play them through Strum or a held chord: each
note brings its own."""
from lib import P


def iv(o2, o3):
    return o2 + 25, o3 + 25


# Minor, spread wide (root, fifth, tenth): detuned saws, bright and short enough for a syncopated riff.
P("rave chord", "chord", "pulse", knobs=dict(width=0, detune=76, voices=3, spread=0), volume=90,
  amp=(0, 80, 70, 58), fenv=(0, 72, 30, 55), filter=("lp24", 84, 24, 92, 64), sends=(14, 26), x=(*iv(7, 15), 0, 127),
  genres=("rave", "house"))
# Major, spread wide: hollow squares held flat under the key, a shallow vibrato (10 cents at 5.6 Hz) for the rotor, at
# its full depth 0.4 s into a note.
P("organ chord", "chord", "pulse", knobs=dict(width=0, detune=10, voices=1, spread=0), volume=56,
  amp=(2, 64, 118, 34), fenv=(0, 48, 0, 40), filter=("lp12", 78, 4, 80, 80), sends=(0, 28),
  lfo=("wobble", 92, 70, 64, 56, 0), x=(*iv(7, 16), 0, 0), genres=("house", "garage"))
# Minor with the ninth, no fifth: rounder and longer than Rave Chord, dry enough to sit under a lead.
P("deep chord", "chord", "pulse", knobs=dict(width=10, detune=34, voices=1, spread=0), volume=127,
  amp=(0, 90, 66, 76), fenv=(0, 74, 20, 70), filter=("lp24", 66, 20, 84, 64), sends=(20, 40), x=(*iv(3, 14), 0, 65),
  genres=("house", "lofi"))
# Major seventh: a soft front, detuned and wide in the room, the cutoff wandering up to an octave above its knob, the
# longest of them.
P("glow chord", "chord", "pulse", knobs=dict(width=20, detune=60, voices=3, spread=0), volume=94,
  amp=(54, 90, 110, 90), fenv=(50, 84, 60, 88), filter=("lp12", 60, 14, 80, 64), sends=(12, 50),
  lfo=("drift", 40, 16, "filter free", 0, 64), x=(*iv(4, 11), 0, 102), genres=("citypop", "chillwave"))
