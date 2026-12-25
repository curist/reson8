# SPDX-License-Identifier: MPL-2.0
"""frames' presets: our LOOM fork's jacquard set (fm1-loom rated-320 83f206e, tools/presets/jacquard.py), all
twenty-nine, every value the fork's but where a line says so, and its own sound renamed with the engine it is now. The
engine (spec docs/superpowers/specs/2026-11-23-frames-engine-6-design.md §6): the digital voice, a frame of a table
scanned. knobs:
table (0 shapes, 1 nasal, 2 grit, 3 vocal, 4 spiral, 5 fold, 6 octaves, 7 glass, 8 chirp), scan (the frame), bend (the
phase bent), ripple (the phase modulated by a second oscillator, slow wobble up to the note's rate); the Sub page
(x) is the scan envelope, at its defaults 0. The tables are bright (40 harmonics): the filters keep them out of 2-5
kHz. An LFO on the scan: lfo=("wave", speed, amount, "synth", 1, shape) (speed 0..7 synced 2/1 .. 1/64, 3 a
quarter; shape 0 square, 1 sine, 2 ramp, 3 saw). The fork's other eighteen (its 2026-10-28 and -29 listening rounds,
and the twelve scan-envelope patches) follow its first eleven below, transcribed from the same file; one name is ours
and not the fork's, `nasal brass`, because this tree already ships a `trumpet` (the hybrid's held instrument)."""
from lib import P

SHAPES, NASAL, GRIT, VOCAL, SPIRAL, FOLD, OCTAVES, GLASS, CHIRP = range(9)

# its sound in a new project: between triangle and saw, a soft filter (the fork's "jacquard", the picker names a track
# after the preset it applies, so this name is what a new frames track carries)
P("frames", "keys", "frames", knobs=dict(table=SHAPES, scan=40, bend=0, ripple=0), volume=104,
  amp=(0, 80, 100, 104), fenv=(0, 72, 20, 60), filter=("lp24", 80, 5, 80, 64), genres=("synthpop",))
# a vowel pad: the vocal table's vowels morphing slowly, wide in the room
P("vowel pad", "pad", "frames", knobs=dict(table=VOCAL, scan=40, bend=0, ripple=10), volume=100,
  amp=(80, 90, 120, 96), fenv=(0, 64, 0, 64), filter=("lp12", 86, 0, 64, 64), sends=(0, 40),
  lfo=("wave", 22, 90, "synth free", 1, 1), genres=("synthpop", "garage"))
# glass keys: the glass table's first primes, plucked. One value is not the fork's: its volume is 127, not 106
# (tools/presets/jacquard.py:19). At the fork's 106 the preset measures -43.7 dBFS on the sound gate's level rule and
# the keys' band starts at -41 (the tree's bus is quieter than the fork's); the volume alone, the level's own knob,
# takes it to -40.6 dBFS, inside the band. Its envelopes, filter, sends and timbre stay the fork's.
P("glass keys", "keys", "frames", knobs=dict(table=GLASS, scan=50, bend=0, ripple=0), volume=127,
  amp=(0, 84, 30, 104), fenv=(0, 66, 10, 60), filter=("lp12", 92, 0, 84, 64), sends=(10, 25), genres=("lofi",))
# the growl: the fold table scanned in sixteenths on a saw, the ladder under it, driven hard (drum and bass)
P("growl", "bass", "frames", knobs=dict(table=FOLD, scan=30, bend=20, ripple=0), mode="mono", volume=100,
  amp=(0, 70, 120, 30), fenv=(0, 60, 40, 40), filter=("ladder", 74, 40, 84, 40),
  lfo=("wave", 5, 110, "synth", 1, 3), char=("drive", 90, 80, 127), genres=("dnb",))
# the wobble: the shapes table swept sine to square in quarters, the filter following: the LFO moves one knob, so its
# envelope opens and closes with a note's first sweep (the envelope neutral, as the fork had it, it stood still)
P("wobble", "bass", "frames", knobs=dict(table=SHAPES, scan=20, bend=0, ripple=0), mode="mono", volume=104,
  amp=(0, 70, 127, 30), fenv=(67, 96, 0, 40), filter=("lp24", 70, 20, 80, 40), lfo=("wave", 3, 110, "synth", 1, 1),
  genres=("dnb",))
# an octave pad: the octaves table near its sine end, slow, tape
P("octave pad", "pad", "frames", knobs=dict(table=OCTAVES, scan=45, bend=0, ripple=0), volume=100,
  amp=(90, 90, 120, 100), fenv=(0, 64, 0, 64), filter=("lp12", 82, 0, 64, 64), sends=(0, 45),
  lfo=("wave", 18, 76, "filter free", 0, 1), char=("tape", 40, 60, 127), genres=("lofi",))
# a spiral pad: the Fibonacci partials coming and going on a slow drift
P("spiral pad", "pad", "frames", knobs=dict(table=SPIRAL, scan=50, bend=10, ripple=20), volume=96,
  amp=(96, 96, 120, 104), fenv=(0, 64, 0, 64), filter=("lp12", 80, 0, 64, 64), sends=(15, 50),
  lfo=("drift", 30, 70, "synth free", 1, 64), genres=("lofi", "synthpop"))
# a chip lead: the grit table's steps, legato, a vibrato coming in
P("chip lead", "lead", "frames", knobs=dict(table=GRIT, scan=30, bend=0, ripple=0), mode="legato", glide=12,
  volume=92, amp=(0, 70, 110, 40), fenv=(0, 64, 0, 64), filter=("lp12", 92, 0, 64, 64), sends=(20, 10),
  lfo=("wobble", 92, 74, 64, 20, 0), genres=("lofi",))
# a shimmer bell: the glass table's high frames, rippling, ringing in the room
P("shimmer", "bell", "frames", knobs=dict(table=GLASS, scan=100, bend=0, ripple=20), volume=100,
  amp=(0, 100, 0, 90), fenv=(0, 64, 0, 64), filter=("lp12", 96, 0, 64, 64), sends=(0, 45), genres=("synthpop",))
# a nasal lead: the climbing resonance, mid-scan, a late vibrato (growing from the note, full after 2 s)
P("nasal lead", "lead", "frames", knobs=dict(table=NASAL, scan=50, bend=0, ripple=0), mode="mono", volume=127,
  amp=(10, 70, 115, 50), fenv=(0, 64, 0, 64), filter=("lp24", 86, 10, 64, 64), sends=(20, 15),
  lfo=("wobble", 92, 74, 64, 20, 0), genres=("synthpop",))
# a digital pluck: the grit table's steps, rippled, the filter's snap, a delay throw
P("digi pluck", "pluck", "frames", knobs=dict(table=GRIT, scan=70, bend=30, ripple=40), volume=108,
  amp=(0, 66, 0, 52), fenv=(0, 54, 0, 50), filter=("lp12", 76, 10, 100, 64), sends=(35, 20),
  genres=("house", "garage"))

# the fork's 2026-10-28 listening round's six (jacquard.py:53-75, 35 kept of 44 candidates)
# (after animal's growl) the vocal table, the scan drifting from the start of each note (the fork's last LFO value,
# 1, was a three-second fade in), ripple for roughness, the ladder driven
P("throat bass", "bass", "frames", knobs=dict(table=VOCAL, scan=50, bend=30, ripple=45), mode="mono", volume=127,
  amp=(0, 70, 110, 40), filter=("ladder", 90, 25, 64, 40), lfo=("drift", 70, 90, "synth", 1, 64),
  char=("drive", 70, 64, 127))
# throat bass as a short chord stab. One value is not the fork's: its volume is 127, not 119 (jacquard.py:59). At the
# fork's 119 the preset measures -46.1 dBFS on the sound gate's level rule, whose band for a stab starts at -46 (the
# tree's bus is quieter than the fork's); the volume alone, the level's own knob, takes it to -45.0 dBFS, inside
# the band. Its envelopes, filter, sends and timbre stay the fork's.
P("throat stab", "stab", "frames", knobs=dict(table=VOCAL, scan=60, bend=40, ripple=50), volume=127,
  amp=(0, 80, 0, 40), filter=("ladder", 92, 40, 64, 64), sends=(10, 15), char=("drive", 50, 64, 127))
# a radio being tuned, the chirp table wandering, crushed
P("radio", "fx", "frames", knobs=dict(table=CHIRP, scan=60, bend=50, ripple=90), volume=127,
  amp=(20, 64, 127, 60), filter=("bp12", 80, 40, 64, 64), sends=(10, 30), lfo=("drift", 70, 110, "synth", 1, 64),
  char=("crush", 60, 64, 127))
# a robot voice, the vocal table switching vowels in eighths, crushed
P("robot vox", "voice", "frames", knobs=dict(table=VOCAL, scan=50, bend=0, ripple=0), volume=77,
  amp=(0, 70, 120, 40), filter=("lp12", 90, 0, 64, 64), sends=(10, 20), lfo=("wave", 4, 110, "synth", 1, 0),
  char=("crush", 70, 64, 127))
# a trumpet, the nasal table, the filter's swell, a late vibrato. The fork's "trumpet" (jacquard.py:70); renamed: this
# tree's preset 4 "trumpet" is the hybrid's held instrument (tools/presets/trumpet.py, 2026-11-19), so the name is all
# that is not the fork's here.
P("nasal brass", "brass", "frames", knobs=dict(table=NASAL, scan=40, bend=0, ripple=0), volume=127,
  amp=(20, 70, 115, 50), fenv=(30, 70, 40, 50), filter=("lp24", 68, 5, 90, 64), sends=(0, 20),
  lfo=("wobble", 92, 74, 64, 20, 0))
# a sitar, the nasal table bent and rippled for the buzz, plucked
P("sitar", "pluck", "frames", knobs=dict(table=NASAL, scan=80, bend=60, ripple=70), volume=127,
  amp=(0, 96, 0, 70), fenv=(0, 74, 20, 60), filter=("lp24", 78, 0, 84, 64), sends=(10, 25))

# the fork's 2026-10-29 listening round's twelve: the scan envelope (x = scan env, attack, decay, direction 0 up / 1
# down) (jacquard.py:77-113, 12 kept of 12)
# a talking pluck, the vowels a -> i in a flick (scan env up, at once, ~80 ms back)
P("vowel pluck", "pluck", "frames", knobs=dict(table=VOCAL, scan=0, bend=0, ripple=0), volume=127,
  amp=(0, 78, 0, 56), filter=("lp12", 96, 0, 64, 64), sends=(15, 25), x=(90, 0, 60, 0))
# a bell, the primes blooming at the strike and dying back to the fundamental
P("prime bell", "bell", "frames", knobs=dict(table=GLASS, scan=0, bend=0, ripple=0), volume=103,
  amp=(0, 100, 0, 96), filter=("lp12", 104, 0, 64, 64), sends=(20, 45), x=(127, 0, 78, 0))
# a punchy bass, the wavefolder opening for a moment on every note
P("fold punch", "bass", "frames", knobs=dict(table=FOLD, scan=8, bend=0, ripple=0), mode="mono", volume=93,
  amp=(0, 72, 110, 30), filter=("lp24", 88, 10, 64, 40), x=(70, 0, 55, 0))
# a swelling pad, the Fibonacci partials arriving over two seconds and leaving slowly
P("fib bloom", "pad", "frames", knobs=dict(table=SPIRAL, scan=10, bend=0, ripple=10), volume=98,
  amp=(90, 90, 120, 104), filter=("lp12", 84, 0, 64, 64), sends=(10, 55), x=(100, 105, 115, 0))
# a zap, the chirp table swept from its steepest frame and back in a few ms
P("chirp zap", "fx", "frames", knobs=dict(table=CHIRP, scan=0, bend=0, ripple=0), volume=127, octave=1,
  amp=(0, 76, 0, 60), filter=("lp12", 110, 0, 64, 64), sends=(30, 20), x=(127, 0, 50, 0))
# an auto-wah lead, the nasal resonance climbing on each note
P("wah lead", "lead", "frames", knobs=dict(table=NASAL, scan=10, bend=0, ripple=0), mode="legato", glide=6,
  volume=122, amp=(0, 70, 110, 40), filter=("lp12", 96, 0, 64, 64), sends=(20, 15), x=(90, 50, 85, 0))
# keys that open into octaves after the strike
P("octave keys", "keys", "frames", knobs=dict(table=OCTAVES, scan=0, bend=0, ripple=0), volume=88,
  amp=(0, 84, 60, 104), filter=("lp12", 92, 0, 64, 64), sends=(10, 25), x=(80, 70, 95, 0))
# (down) a square that starts as a sine and grows back into itself
P("soft square", "keys", "frames", knobs=dict(table=SHAPES, scan=127, bend=0, ripple=0), volume=77,
  amp=(0, 80, 90, 104), filter=("lp24", 86, 5, 64, 64), sends=(10, 20), x=(127, 0, 82, 1))
# (down) a vocal "yow", from u up through the vowels and back
P("yow", "voice", "frames", knobs=dict(table=VOCAL, scan=127, bend=0, ripple=0), mode="mono", glide=10,
  volume=109, amp=(10, 80, 110, 50), filter=("lp12", 92, 0, 64, 64), sends=(15, 30), x=(110, 40, 90, 1))
# a crunchy stab, the grit table stepping up and back in an eighth
P("grit stab", "stab", "frames", knobs=dict(table=GRIT, scan=30, bend=0, ripple=0), volume=80,
  amp=(0, 72, 0, 40), filter=("lp24", 90, 20, 70, 64), sends=(20, 20), x=(80, 0, 70, 0))
# a slow grit pad, the steps coming in over three seconds
P("grain pad", "pad", "frames", knobs=dict(table=GRIT, scan=0, bend=0, ripple=15), volume=74,
  amp=(96, 96, 120, 104), filter=("lp12", 80, 0, 64, 64), sends=(10, 50), x=(60, 112, 122, 0))
# a pluck that bends as it opens (bend fixed, the shapes table from sine to saw and back)
P("bent pluck", "pluck", "frames", knobs=dict(table=SHAPES, scan=0, bend=40, ripple=0), volume=123,
  amp=(0, 68, 0, 46), filter=("lp12", 100, 0, 64, 64), sends=(20, 25), x=(84, 0, 64, 0))
