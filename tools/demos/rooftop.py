#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Rooftop, Night Bus at 110 BPM in G minor. Run python3 tools/demos/rooftop.py --check.

The verse is a two-chord Dorian vamp, Gm9 | C9: only F and A move, down a step each, so the organ's stabs rock between
two shapes. The chorus lifts to Ebmaj9 | F6/9 | Gm9 | Gm9 and the flute sings over it while the pluck picks the
chords. The break drops to the Rhodes alone, then the organ comes back under the flute.
"""
from bands.night_bus import night_bus
from songkit import Clip, Master, Pump, Song, drums, held, lane, line, mod_pat, notes, picking, stabs, voicings

song = Song("rooftop", "Rooftop — Night Bus in G minor", 110, "rooftop", band="keys", groove="swing",
            master=Master(eq=(67, 64, 60), comp=34, pump=Pump(20, "kick", 48, False), level=108),
            about=["Verse Gm9 | C9, chorus Ebmaj9 | F6/9 | Gm9 | Gm9. Organ stabs, the flute's tune, the pluck picks.",
                   "intro, verse, chorus, verse, chorus, break, return, chorus (16), outro."])
kit, bass, rhodes, organ, pad, pluck, flute, bell = night_bus(song)

V = voicings("Bb3 D4 F4 A4 | Bb3 D4 E4 G4")
C = voicings("G3 Bb3 D4 F4 | A3 C4 D4 G4 | Bb3 D4 F4 A4 | A3 D4 F4 Bb4")
VPAD = voicings("D5 F5 A5 | D5 E5 G5")
CPAD = voicings("D5 F5 G5 | C5 E5 G5 | D5 F5 A5 | D5 F5 Bb5")

# The organ: the house stab, the and of one, the e of two, the and of three; the last bar's fourth stab pushes across.
VAMP = stabs(V * 2, at=(2, 7, 10), vel=(98, 84), len_=1).pattern(1, 50, 32)
CHORUS_O = stabs(C, at=(2, 7, 10, 14), vel=(94, 80), len_=1).pattern(1, 50, 32)
SPARE_O = stabs(V * 2, at=(2,), vel=(88, 88), len_=3).pattern(1, 50, 32)

# The bass: a root on the one, octave and fifth around the clap.
FIG = [(0, 0, 2, 110, 0), (3, 12, .75, 90, 0), (7, 0, 1, 98, 0), (10, 7, 1.5, 100, 0), (14, 12, .75, 86, 0)]
LATE = [(0, 0, 4, 108, 0), (7, 0, 1, 94, 0), (10, 12, 1, 92, 0), (13, 7, 2, 96, 0)]
BASS_V = line([("G1", FIG), ("C2", FIG), ("G1", FIG), ("C2", LATE)]).pattern(1, 50, 32)
BASS_C = line([("Eb2", FIG), ("F1", FIG), ("G1", FIG), ("G1", LATE)]).pattern(1, 50, 32)
BASS_HOLD = line([("G1", [(0, 0, 14, 100, 0)]), ("C2", [(0, 0, 14, 98, 0)])])


def written(*bars) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], len(bars))


# The flute, sung: the verse climbs Bb C D and leans on E over C9; the chorus falls from G and lands on D.
VERSE = written([(2, 2, "Bb4", 90), (4, 2, "C5", 92), (6, 6, "D5", 100), (13, 2, "F5", 88)],
                [(0, 4, "E5", 96), (4, 2, "D5", 86), (8, 5, "G4", 90), (14, 2, "Bb4", 84)],
                [(2, 2, "Bb4", 90), (4, 2, "C5", 92), (6, 4, "D5", 98), (10, 2, "F5", 90), (12, 4, "A5", 100)],
                [(0, 6, "G5", 98), (8, 2, "F5", 88), (10, 4, "E5", 90), (14, 2, "D5", 86)])
CHORUS = written([(0, 6, "D5", 98), (8, 2, "Bb4", 86), (10, 5, "F5", 96)],
                 [(0, 6, "G5", 102), (8, 2, "F5", 88), (10, 5, "D5", 94)],
                 [(0, 8, "F5", 96), (10, 3, "D5", 88), (13, 2, "C5", 84)],
                 [(0, 12, "D5", 92)])
# The pluck picks the chorus chords in eighths; the bell rings the top note every other bar.
PICK = picking(C, order=(3, 1, 2, 0, 2, 1, 3, 2), every=2, vel=(92, 74), len_=1).pattern(1, 50, 24)
PICK_V = picking(V * 2, order=(3, 1, 2, 0, 2, 1, 3, 2), every=2, vel=(88, 70), len_=1).pattern(1, 50, 24)
BELL = written([(0, 8, "F6", 76)], [], [(0, 8, "A6", 74)], [(6, 8, "D6", 70)])

# The kit: 1 kick, 3 closed hat, 4 open hat, 5 clap, 8 conga, 9 shaker, 11 FM blip.
FOUR = "x...x...x...x..."
INTRO_K = drums(2, s1=FOUR, s4="..o...o...o...o.", s8="......g......o.." "...g......g.....").pattern(1, 50, 32)
VERSE_K = drums(2, s1=FOUR, s5="....x.......x...", s4="..o...o...o...o.", s9="ggogggogggogggog",
                s8="......g......o.." "...g......g..o.o").pattern(1, 50, 32)
CHORUS_K = (VERSE_K + drums(2, s3="g.......g.g.....", s11="." * 30 + "4.")).pattern(1, 50, 32)
BREAK_K = drums(2, s9="g...g...g...g...", s8="......g......o.." "...g......g.....").pattern(1, 50, 32)
RETURN_K = drums(8, s1=FOUR, s9="ggogggogggogggog", s4="..o...o...o...o.",
                 s5="." * 112 + "....x...x.x.xxxx").pattern(1, 50, 32)

# The MOD track, a bar a step.
DUSK = mod_pat(8, 16,
               lane("mst", "mfilt", "slow_end", bars={0: 28, 7: 64}),
               lane(organ, "cut", "smooth", bars={0: 50, 7: 90}))
SWAY = mod_pat(8, 16,
               lane(organ, "cut", "smooth", bars={0: 80, 4: 108, 7: 84}),
               lane(organ, "send1", "smooth", bars={0: 14, 6: 40, 7: 14}))
HUSH = mod_pat(8, 16,
               lane(rhodes, "send2", "smooth", bars={0: 30, 4: 76, 7: 44}),
               lane(pad, "cut", "smooth", bars={0: 50, 7: 96}))
CLIMB = mod_pat(8, 16,
                lane("mst", "mfilt", "slow_start", bars={0: 64, 4: 64, 7: 92}),
                lane(flute, "send1", "step", bars={0: 26, 7: 84}))
OPEN = mod_pat(16, 16,
               lane("mst", "mfilt", "step", bars={0: 64}),
               lane(flute, "send1", "step", bars={0: 26}),
               lane(organ, "cut", "smooth", bars={0: 84, 8: 110, 15: 88}))
NIGHT = mod_pat(8, 16,
                lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 22}),
                lane(organ, "send2", "smooth", bars={0: 26, 7: 70}))

intro = song.part("stairs", 8, {kit: INTRO_K, organ: SPARE_O, pad: held(VPAD * 2, len_=15.5, vel=64)}, mod=DUSK,
                  about="Kick, open hat and conga; the organ held long, the low-pass opening.")
verse = song.part("verse", 8, {kit: VERSE_K, bass: BASS_V, organ: VAMP, flute: VERSE}, mod=SWAY)
chorus = song.part("chorus", 8, {kit: CHORUS_K, bass: BASS_C, organ: CHORUS_O, pad: held(CPAD, len_=15.5, vel=66),
                                 pluck: PICK, flute: CHORUS}, mod=SWAY)
brk = song.part("skyline", 8, {kit: BREAK_K, bass: BASS_HOLD, rhodes: held(V * 2, len_=15, vel=80),
                               pad: held(VPAD * 2, len_=15.5, vel=64), bell: BELL}, mod=HUSH,
                about="No kick: the Rhodes holds the vamp, the bell above it.")
back = song.part("return", 8, {kit: RETURN_K, bass: BASS_HOLD, organ: VAMP, flute: VERSE,
                               pad: held(VPAD * 2, len_=15.5, vel=64)}, mod=CLIMB,
                 about="The kick back with the organ; the clap rolls in the last bar, the flute's delay pushed.")
last = song.part("chorus II", 16, {kit: CHORUS_K, bass: BASS_C, organ: CHORUS_O, pad: held(CPAD, len_=15.5, vel=66),
                                   pluck: PICK, flute: CHORUS, bell: BELL}, mod=OPEN)
outro = song.part("last light", 8, {kit: INTRO_K, bass: BASS_V, organ: SPARE_O, pluck: PICK_V}, mod=NIGHT)
song.order(intro, verse, chorus, verse, chorus, brk, back, last, outro)

if __name__ == "__main__":
    song.main()
