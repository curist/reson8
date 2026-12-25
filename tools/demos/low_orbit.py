#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Low Orbit, Haze at 104 BPM in E major: ambient house. Run python3 tools/demos/low_orbit.py --check.

Two bars a chord: Emaj9 | Amaj9 | C#m9 | Bsus. G# and B sit in every chord, so the piano's one figure floats over all
of them unchanged. The rain and the theremin open the song before any drums; the kick arrives muffled and opens over
sixteen bars. In the middle the drums leave again and the comet sweeps into the return.
"""
from bands.haze import haze
from songkit import Clip, Master, Pump, Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("low_orbit", "Low Orbit — Haze in E major", 104, "loworbit", band="keys", groove="swing",
            master=Master(eq=(66, 62, 62), comp=30, pump=Pump(16, "kick", 50, False), level=108),
            about=["Emaj9 | Amaj9 | C#m9 | Bsus, two bars each. The piano's figure, the theremin's tune, rain.",
                   "rain, kick under the filter, orbit (16), drift, return (16), fade."])
kit, bass, pad, piano, lead, rain, bell, comet = haze(song)

ROOTS = ["E1", "E1", "A1", "A1", "C#2", "C#2", "B1", "B1"]
CH = voicings("G#3 B3 D#4 F#4 | G#3 B3 C#4 E4 | G#3 B3 D#4 E4 | A3 B3 E4 F#4")
PADV = voicings("B4 D#5 G#5 | B4 C#5 G#5 | B4 E5 G#5 | B4 E5 F#5")
PADS = held([v for v in PADV for _ in range(2)], len_=15.75, vel=68)
LOW = held([c for c in CH for _ in range(2)], len_=15.5, vel=60)

# The drone bass: the root long, the fifth and the octave late in the bar, quiet.
FIG = [(0, 0, 7, 104, 0), (10, 7, 2, 84, 0), (13, 12, 2.5, 80, 0)]
BASS = line((r, FIG) for r in ROOTS).pattern(1, 50, 26)
BASS_HOLD = line((r, [(0, 0, 15, 96, 0)]) for r in ROOTS)


def written(*bars) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], len(bars))


# The piano: two bars, rising G# B D# F#, then E and B let ring. It never changes; the chords change under it.
FIGURE = written([(0, 2, "G#4", 96), (3, 2, "B4", 88), (6, 2, "D#5", 92), (10, 5, "F#5", 100)],
                 [(2, 3, "E5", 90), (6, 8, "B4", 86)]).pattern(1, 50, 26)
FIGURE_HI = written([(0, 2, "G#5", 92), (3, 2, "B5", 84), (6, 2, "D#6", 88), (10, 5, "F#6", 96)],
                    [(2, 3, "E6", 86), (6, 8, "B5", 82)]).pattern(1, 50, 26)

# The theremin's tune, eight bars a chord's two: falling from B to C#, then climbing back to G#.
TUNE = written([(4, 10, "B5", 90)], [(0, 4, "G#5", 84), (6, 9, "F#5", 88)],
               [(2, 12, "E5", 86)], [(0, 6, "C#5", 80), (8, 7, "E5", 84)],
               [(4, 10, "D#5", 88)], [(0, 4, "E5", 84), (6, 9, "F#5", 90)],
               [(2, 12, "G#5", 92)], [(0, 8, "F#5", 86), (10, 5, "E5", 80)])
RAIN = written([(0, 30, ("B4", "F#5"), 70)], [], [(0, 30, ("C#5", "G#5"), 66)], [],
               [(0, 30, ("B4", "E5"), 68)], [], [(0, 30, ("A4", "F#5"), 66)], [])
BELL = written([(6, 4, "B5", 72)], [(10, 4, "E6", 66)], [(6, 4, "C#6", 70)], [(10, 4, "G#5", 64)])
SWEEP = notes([(0, 0, 60, 80, "E4")], 8)

# The kit: 1 kick, 4 open hat, 5 clap, 8 conga, 9 shaker, 10 pluck.
FOUR = "x...x...x...x..."
PULSE_K = drums(2, s1=FOUR, s9="g...g...g...g...").pattern(1, 50, 26)
ORBIT_K = drums(2, s1=FOUR, s4="..o...o...o...o.", s9="g.g.gog.g.g.gog.", s5="....g.......g...",
                s8="......g.......g." "..........g..g..").pattern(1, 50, 26)
LIFT_K = (ORBIT_K + drums(2, s10="." * 22 + "3........3")).pattern(1, 50, 26)
DRIFT_K = drums(2, s8="......g.......g." "..........g..g..", s9="g...g...g...g...").pattern(1, 50, 26)

# The MOD track, a bar a step.
FOG = mod_pat(8, 16,
              lane("mst", "mfilt", "slow_end", bars={0: 30, 7: 52}),
              lane(pad, "cut", "smooth", bars={0: 40, 7: 80}))
DAWN = mod_pat(16, 16,
               lane("mst", "dfilt", "slow_end", bars={0: 22, 15: 64}),
               lane("mst", "mfilt", "smooth", bars={0: 52, 8: 64}),
               lane(piano, "send1", "smooth", bars={0: 60, 15: 36}))
ORBIT = mod_pat(16, 16,
                lane(pad, "cut", "smooth", bars={0: 80, 8: 108, 15: 84}),
                lane(rain, "send2", "smooth", bars={0: 50, 8: 90, 15: 60}))
DRIFT = mod_pat(8, 16,
                lane("mst", "mfilt", "slow_start", bars={0: 64, 6: 64, 7: 90}),
                lane(lead, "send1", "smooth", bars={0: 30, 7: 80}))
HOME = mod_pat(16, 16,
               lane("mst", "mfilt", "step", bars={0: 64}),
               lane(lead, "send1", "step", bars={0: 30}),
               lane(pad, "cut", "smooth", bars={0: 84, 12: 110, 15: 96}))
FADE = mod_pat(8, 16,
               lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 20}),
               lane(piano, "send2", "smooth", bars={0: 56, 7: 96}))

rain_in = song.part("rain", 8, {pad: PADS, rain: RAIN, lead: TUNE}, mod=FOG,
                    about="Pad, rain and the theremin under the low-pass; no drums.")
pulse = song.part("pulse", 16, {kit: PULSE_K, bass: BASS, pad: PADS, piano: FIGURE}, mod=DAWN,
                  about="The kick muffled, opening over sixteen bars; the bass and the piano's figure.")
orbit = song.part("orbit", 16, {kit: ORBIT_K, bass: BASS, pad: PADS, piano: FIGURE, lead: TUNE, bell: BELL},
                  mod=ORBIT)
drift = song.part("drift", 8, {kit: DRIFT_K, bass: BASS_HOLD, pad: PADS, rain: RAIN, piano: FIGURE_HI,
                               comet: SWEEP}, mod=DRIFT,
                  about="The kick out, the figure an octave up, the comet sweeping into the return.")
back = song.part("return", 16, {kit: LIFT_K, bass: BASS, pad: PADS, piano: FIGURE, lead: TUNE, bell: BELL,
                                rain: RAIN}, mod=HOME)
fade = song.part("fade", 8, {kit: PULSE_K, bass: BASS_HOLD, pad: PADS, piano: FIGURE_HI, rain: RAIN}, mod=FADE)
song.order(rain_in, pulse, orbit, drift, back, fade)

if __name__ == "__main__":
    song.main()
