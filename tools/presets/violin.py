# SPDX-License-Identifier: MPL-2.0
"""violin's preset, "violin" (the held instruments, 2026-11-19): the third held set, at identity 6 -- the University of
Iowa MIS violin 2012, arco, mf, mono, cut into one note each by tools/iowa_cut.py for its six roots 62, 68, 76, 84, 89,
93, with VSCO 2 CE's solo violin vibrato borrowed at half its depth for the motion, as tools/hybrid_cal.py --set violin
measured it (tools/hybrid/violin/{violin.rec,violin.atk}). E1 is the set (5 = violin; 0 is the builtin piano, 1 guitar,
2 bass, 3 flute, 4 trumpet); the role is strings, at the keys' own octave.

Tone and decay at 64, as the flute's and the trumpet's. A held set's partials never decay, so the amp envelope holds at full
sustain and releases at 96 with the damper at 100, together about 0.5 s to -60 dB (81 and 64, about 0.19 s, sounded cut off). It opens at 70, 160 ms
(2026-11-25): the bow-on scrape, ~60 ms into the recorded attack, was too much in a song (Hillside's lead); a slower
attack is still rising when it comes, 6 dB softer at 70 (9 at 75). The owner's round, in the song: 70 and 75 could be
used, 0 and 65 not; 70, so a short note still speaks. (38 and 78 ms, tried first, had nearly opened by the scrape.) No track
filter, dry. x = (rate, motion, width, hammer) = (64, 64, 0, 64): rate 64 is the recording's own vibrato rate
(2^((X1 - 64) / 64) of it, a held set's X1), motion 64 the borrowed vibrato at half VSCO's measured depth (the round
preferred it to 0 at E5), width 0, the hammer neutral. The recorded attack is
120 ms a zone; the computed tail takes over from there.

The rounds (23 rows, then 46 for the full range, two controls clean in each): the set was preferred to the Iowa take in
every row that played one -- 18 of 18, then 40 of 40, the top end (A5 to C7) and every seam-crossing phrase among them --
the recording never once; 16 against 12 partials made no difference at A4 or on the chord, nor did motion 64 against
127."""
from lib import P

OPEN = ("dynamic", 127, 0, 64, 64)

P("violin", "strings", "felt", knobs={"set": 5, "tone": 64, "decay": 64, "damper": 100},
  volume=100, amp=(70, 64, 127, 96), fenv=(0, 64, 0, 40), filter=OPEN, x=(64, 64, 0, 64), second="lead")
