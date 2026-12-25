#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Last Train, Night Bus at 114 BPM in F minor. Run python3 tools/demos/last_train.py --check.

Fm9 | Dbmaj9 | Bbm9 | Cm7. The Rhodes keeps Ab and C on top of every chord and moves one or two notes, so the turn
sounds like one chord leaning. The pluck's hook answers itself through the dotted-eighth delay; the flute takes the
second verse and the break, and both play together in the drop.
"""
from bands.night_bus import night_bus
from songkit import Clip, Master, Pump, Song, drums, held, lane, line, mod_pat, notes, stabs, voicings

song = Song("last_train", "Last Train — Night Bus in F minor", 114, "lasttrain", band="keys", groove="swing",
            master=Master(eq=(68, 64, 58), comp=36, pump=Pump(22, "kick", 46, False), level=108),
            about=["Fm9 | Dbmaj9 | Bbm9 | Cm7. Rhodes, vowel pad, the pluck's hook through the delay, then the flute.",
                   "intro, groove, hook, second verse, hook, break, build, drop (16), outro."])
kit, bass, rhodes, organ, pad, pluck, flute, bell = night_bus(song)

ROOTS = ["F1", "Db2", "Bb1", "C2"]
A = voicings("Ab3 C4 Eb4 G4 | Ab3 C4 Eb4 F4 | Ab3 C4 Db4 F4 | Bb3 C4 Eb4 G4")
PAD = voicings("C5 Eb5 G5 | C5 F5 Ab5 | Db5 F5 Ab5 | C5 Eb5 G5")

# The bass stays off the kick: the root just after it, the octave on the and, the fifth pushing into the next beat.
GROOVE_B = [(0, 0, 1.5, 110, 0), (3, 0, 1, 92, 0), (6, 12, 1, 98, 0), (10, 0, 1.5, 104, 0), (13, 7, 1, 94, 0),
            (15, 12, .5, 80, 0)]
SPARE_B = [(0, 0, 6, 108, 0), (10, 0, 1.5, 98, 0), (13, 7, 1.5, 90, 0)]
BASS = line((r, GROOVE_B) for r in ROOTS).pattern(1, 50, 30)
BASS_SPARE = line((r, SPARE_B) for r in ROOTS).pattern(1, 50, 30)

# The Rhodes: a long chord on the one, a short push on the and of two, a ghost before the bar line.
CHORDS = notes([(b, s, ln, v, A[b] if s != 14 else A[b][1:])
                for b in range(4) for s, ln, v in ((0, 5, 88), (6, 1.5, 74), (14, 1, 60))]).pattern(1, 50, 30)
LONG = held(A, len_=15.5, vel=76)
PADS = held(PAD, len_=15.5, vel=66)


def written(*bars) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], len(bars))


# The hook: the minor pentatonic in eighths and offbeats, rising to G over Fm9, falling back through Ab over Db and Bbm.
HOOK = written([(0, 1, "C5", 100), (3, 1, "Eb5", 88), (6, 1, "F5", 94), (8, 2, "G5", 102), (11, 1, "F5", 84),
                (14, 1, "Eb5", 86)],
               [(0, 1, "F5", 96), (3, 1, "Eb5", 84), (6, 1, "C5", 88), (8, 2, "Ab4", 94), (11, 1, "C5", 84),
                (14, 1, "Eb5", 86)],
               [(0, 1, "Db5", 96), (3, 1, "C5", 84), (6, 1, "Ab4", 86), (8, 2, "F4", 92), (11, 1, "Ab4", 84),
                (14, 1, "C5", 86)],
               [(0, 1, "C5", 98), (3, 1, "Eb5", 86), (6, 2, "G5", 96), (10, 1, "F5", 88), (12, 1, "Eb5", 86),
                (14, 2, "Bb4", 84)]).pattern(1, 50, 24)
HOOK_HALF = written([(0, 1, "C5", 92), (8, 2, "G5", 94)], [(0, 1, "F5", 90), (8, 2, "Ab4", 88)],
                    [(0, 1, "Db5", 90), (8, 2, "F4", 86)], [(0, 1, "C5", 92), (6, 2, "G5", 90)])

# The flute's tune, eight bars: a question that climbs to Ab, an answer that climbs to C and settles on Eb.
TUNE = written([(2, 5, "C5", 96), (8, 2, "Eb5", 90), (11, 4, "F5", 98)],
               [(0, 6, "Ab5", 100), (8, 3, "G5", 88), (12, 3, "F5", 86)],
               [(2, 8, "F5", 94), (12, 2, "Eb5", 84), (14, 2, "Db5", 82)],
               [(0, 10, "C5", 92), (12, 3, "Bb4", 80)],
               [(2, 5, "C5", 96), (8, 2, "Eb5", 90), (11, 4, "F5", 98)],
               [(0, 6, "Ab5", 102), (8, 2, "Bb5", 94), (11, 4, "C6", 100)],
               [(0, 4, "Bb5", 94), (4, 4, "Ab5", 88), (8, 6, "F5", 92)],
               [(0, 6, "G5", 90), (8, 7, "Eb5", 86)])
BELL = written([(0, 8, "G6", 76)], [(0, 8, "F6", 72)], [(0, 8, "F6", 74)], [(4, 8, "Eb6", 70)])

# The kit: 1 kick, 3 closed hat, 4 open hat, 5 clap, 8 conga, 9 shaker, 10 string.
FOUR = "x...x...x...x..."
INTRO_K = drums(1, s1=FOUR, s9="g.g.g.g.g.g.g.g.").pattern(1, 50, 30)
MAIN_K = drums(2, s1=FOUR, s5="....x.......x...", s4="..o...o...o...o.", s9="g.ggg.ogg.ggg.og",
               s8="......g....o.." "g." + "......g...g..o.o").pattern(1, 50, 30)
LIFT_K = (MAIN_K + drums(2, s3="g.......g.....g.", s10="." * 16 + "..........4.....")).pattern(1, 50, 30)
BREAK_K = drums(2, s9="g...g...g...g...", s8="......g....o...." "......g...g.....").pattern(1, 50, 30)
BUILD_K = drums(4, s1=FOUR, s4="..o...o...o...o.", s9="g.ggg.ogg.ggg.og",
                s5="." * 32 + "....x.......x..." + "....x...x.x.xxxx").pattern(1, 50, 30)

# The MOD track, a bar a step.
DAWN = mod_pat(16, 16,
               lane("mst", "mfilt", "slow_end", bars={0: 24, 12: 64}),
               lane(pad, "cut", "smooth", bars={0: 40, 15: 96}))
TIDE = mod_pat(8, 16,
               lane(rhodes, "cut", "smooth", bars={0: 72, 4: 104, 7: 80}),
               lane(pluck, "send1", "smooth", bars={0: 30, 6: 60, 7: 36}))
LOW = mod_pat(16, 16,
              lane("mst", "dfilt", "slow_start", bars={0: 64, 8: 64, 15: 30}),
              lane(rhodes, "send2", "smooth", bars={0: 30, 7: 80, 15: 40}))
RISE = mod_pat(4, 16,
               lane("mst", "mfilt", "slow_start", bars={0: 64, 3: 94}),
               lane(flute, "send1", "step", bars={0: 26, 3: 90}))
OPEN = mod_pat(16, 16,
               lane("mst", "mfilt", "step", bars={0: 64}),
               lane(flute, "send1", "step", bars={0: 26}),
               lane(bass, "cut", "smooth", bars={0: 56, 8: 56, 12: 76, 15: 60}))
DUSK = mod_pat(8, 16,
               lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 22}),
               lane(pad, "cut", "smooth", bars={0: 96, 7: 44}))

intro = song.part("platform", 8, {kit: INTRO_K, pad: PADS, rhodes: LONG}, mod=DAWN,
                  about="Kick, shaker and long chords under the mix's low-pass.")
groove = song.part("doors", 8, {kit: MAIN_K, bass: BASS, rhodes: CHORDS, pad: PADS}, mod=DAWN,
                   about="The bass and the Rhodes' pushes; the low-pass still opening.")
hook = song.part("hook", 8, {kit: LIFT_K, bass: BASS, rhodes: CHORDS, pad: PADS, pluck: HOOK}, mod=TIDE)
verse = song.part("window", 8, {kit: MAIN_K, bass: BASS, rhodes: CHORDS, pluck: HOOK_HALF, flute: TUNE}, mod=TIDE,
                  about="The flute's tune, the hook thinned to its downbeats.")
brk = song.part("tunnel", 8, {kit: BREAK_K, bass: BASS_SPARE, rhodes: LONG, pad: PADS, flute: TUNE}, mod=LOW,
                about="No kick; the Rhodes held and washed into the plate, the drums closing for the build.")
build = song.part("lights", 4, {kit: BUILD_K, bass: BASS_SPARE, rhodes: CHORDS, pad: PADS, pluck: HOOK_HALF},
                  mod=RISE, about="The high-pass rises, the clap rolls, the flute's delay pushed into the drop.")
drop = song.part("express", 8, {kit: LIFT_K, bass: BASS, rhodes: CHORDS, pad: PADS, pluck: HOOK, flute: TUNE,
                                bell: BELL}, mod=OPEN, about="Everything; the bass opening in the second half.")
outro = song.part("terminus", 8, {kit: INTRO_K, bass: BASS_SPARE, pad: PADS, pluck: HOOK_HALF}, mod=DUSK)
song.order(intro, groove, hook, verse, hook, brk, build, (drop, 16), outro)

if __name__ == "__main__":
    song.main()
