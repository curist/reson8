# SPDX-License-Identifier: MPL-2.0
"""The pulse's presets (EG_PULSE, app/dsp/pulse.h): five of round 1's seven frozen patches (record
docs/reson8/30-engine-spikes-round-1.md), with the values the bake-off rendered them at -- the hybrid's defaults plus
each patch's own bytes, on the shipped rung pulse/naive. tests/host/engines_match.py renders every one against its
frozen patch and requires the two equal bit for bit, so a value here is the patch's, not a taste.

knobs: width (0: a square, 127: 0.05), detune, voices (a count, 1..7), spread; these six give the three new ones as
0 / 1 / 0 and their X page as 0, so they sound as the frozen patches (the pulse pad's spec §4). The voice's SVF and
filter envelope are the pulse's subtractive part; PWM would be the LFO on E1. reed first: the pulse's sound in a new
project (the owner's favourite new sound).

pulse pad, the seventh, was cut: the bake-off played it through the spike hook on a hybrid track,
where an LFO on an engine knob is scaled by that knob's range in the track's engine (the hybrid's E1, the set, 0..2), so
the PWM marked was 2/127 of its LFO amount's -- a steady pulse -- and the real PWM at the patch's own depth was not a
sound worth keeping. A proper pad is left to an engine suited to one.

chip, round 1's sixth patch, retired with the lofi engine: two engines of one chip family is what
knit and rayon were removed for, and their own five LOFI factory sounds are lofi's presets (tools/presets/lofi.py)."""
from lib import P

P('reed', 'lead', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 0}, mode='poly', volume=100, amp=(30, 64, 120, 50), fenv=(0, 60, 0, 40), filter=('lp12', 70, 20, 64, 64), lfo=('wobble', 3, 70, 64, 60, 1), char=None, x=(0, 0, 0, 0))
P('pulse bass', 'bass', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 0}, mode='mono', volume=100, amp=(0, 70, 100, 40), fenv=(0, 50, 40, 40), filter=('lp24', 80, 20, 90, 64), lfo=None, char=None, x=(0, 0, 0, 0))
P('pulse lead', 'lead', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 56}, mode='poly', volume=100, amp=(0, 60, 100, 40), fenv=(0, 60, 0, 40), filter=('lp12', 100, 50, 64, 64), lfo=('wobble', 3, 72, 64, 60, 1), char=None, x=(0, 0, 0, 0))
P('pulse brass', 'brass', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 14}, mode='poly', volume=100, amp=(10, 60, 100, 40), fenv=(30, 60, 70, 40), filter=('lp24', 85, 20, 100, 64), lfo=None, char=None, x=(0, 0, 0, 0))
P('pulse pluck', 'pluck', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 42}, mode='poly', volume=100, amp=(0, 60, 40, 40), fenv=(0, 45, 0, 40), filter=('lp24', 50, 50, 110, 64), lfo=None, char=None, x=(0, 0, 0, 0))

# the pad engine's presets (the pulse pad's spec §7, plan Task 7), from the owner's blind round (2026-11-18, marks in
# docs/reson8/36): the voice count was not heard (1..7) and detune was (80 preferred), so few voices, wide; spread was
# not heard on a held chord and stays 0; the naive saw (no difference heard). Then a second round on these: wide pad
# against knit's ensemble "either" (a PWM pad lost to it, and was not told from wide pad: cut), pulse stab preferred to
# trio's min stab, metal ring "either" against trio's ring bell, supersaw preferred to reed. Volumes set after the
# rounds (pairs are level-matched): wide pad +4 dB, its slow attack on the short phrase; the stab and the ring -2 dB.
P('wide pad', 'pad', 'pulse', knobs={"width": 20, "detune": 80, "voices": 3, "spread": 0}, mode='poly', volume=127, amp=(80, 80, 120, 90), fenv=(60, 80, 80, 90), filter=('lp24', 85, 20, 70, 64), sends=(0, 40), lfo=None, char=None, x=(0, 0, 0, 64), second='strings')
P('supersaw', 'lead', 'pulse', knobs={"width": 0, "detune": 80, "voices": 3, "spread": 0}, mode='poly', volume=100, amp=(0, 64, 110, 50), fenv=(0, 70, 60, 50), filter=('lp24', 100, 20, 64, 64), sends=(20, 20), lfo=None, char=None, x=(0, 0, 0, 127))
P('pulse stab', 'stab', 'pulse', knobs={"width": 20, "detune": 30, "voices": 2, "spread": 0}, mode='poly', volume=90, amp=(0, 64, 40, 45), fenv=(0, 55, 0, 45), filter=('lp24', 75, 30, 100, 64), sends=(20, 0), lfo=None, char=None, x=(28, 32, 0, 0), second='chord')
P('metal ring', 'bell', 'pulse', knobs={"width": 0, "detune": 0, "voices": 1, "spread": 0}, mode='poly', volume=90, amp=(0, 85, 30, 85), fenv=(0, 70, 30, 80), filter=('lp12', 110, 20, 64, 64), sends=(0, 40), lfo=None, char=None, x=(32, 0, 127, 0))

# the bass articulation spike's two (record docs/reson8/45): kept beside `pulse bass`
# and `growl`, each on a line written with ties and glides. Both legato with a glide, so a step that reaches the next
# slides into it and one that does not starts again; their bytes are the drafts the rounds heard.
# Rubber: a round resonant square, the filter envelope bouncing it open on each note and settling
P('rubber', 'bass', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 0}, mode='legato', glide=8, volume=100, amp=(0, 70, 110, 40), fenv=(0, 62, 25, 50), filter=('lp24', 52, 55, 100, 64), lfo=None, char=None, x=(0, 0, 0, 0))
# Squelch: the same family pushed, the ladder near self-oscillation, a deep short envelope, driven
P('squelch', 'bass', 'pulse', knobs={"detune": 0, "voices": 1, "spread": 0, "width": 0}, mode='legato', glide=10, volume=100, amp=(0, 70, 115, 36), fenv=(0, 56, 0, 45), filter=('ladder', 40, 100, 118, 64), lfo=None, char=('drive', 70, 64, 127), x=(0, 0, 0, 0))
