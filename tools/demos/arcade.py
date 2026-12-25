#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Arcade: one set-piece through a coin-op's scenes, played entirely on h1's PIP.

h1's PIP is the chip instrument — a pulse with a duty, the 16-step triangle, PWM, an arpeggiated chord (TRIAD), the
4-bit wave and the shift-register noise — so this score puts it where it belongs: the game the sound would be scored
for, the scenes a chip soundtrack has to cover, rather than the six presets one after another.

  logo     the fanfare, the crash, the theme's opening figure
  level    the theme in F (F - Dm - Bb - C): the pulse's hook, the triangle jumping octaves, PWM sixteenths under it
  climb    the same players over Bb - C - F - Dm, a sequence stepping up, the noise sweeping up behind it
  bridge   the relative minor, thin (hats and rim), then the full kit under the answer
  boss     D minor, chromatic and driving: sixteenth hats, the hook down in the pulse's low register, noisier
  reprise  the theme again, full, PIP's LEAP algorithm (X2 4) sparkling an octave above it
  cleared  the cadence: the fanfare returns, TRIAD strikes the chord, the noise sweeps up, F rings
  credits  Bb major, half-speed felt: PWM holds the chords, the WAVE algorithm sings the end title, TRIAD rings a bell

Where each preset's own controls earn their place: SHAPE chooses TRIAD's chord quality (a lock per bar — major on the
I and IV, minor on the ii and the others), ZAP makes the triangle fall into each note, WOBBLE is the wave's late
vibrato in the credits, CRUNCH is the boss's grit. Writes arcade.xy; --check renders it with each
paragraph's peaks. Run from anywhere: python3 tools/demos/arcade.py [--check]"""
from songkit import BAR, Clip, Song, drums, held, line, midi, name, notes

song = Song("arcade", "Arcade: one set-piece through a coin-op's scenes, all of it h1's PIP", 150, project="arcade",
            band="chip",                                # (its kit: Wire, digisophie's hard metallic one)
            about=["PIP only: pulse, stairs, pwm, triad, wave and noise, LEAP on X2 for the sparkle.",
                   "The scenes in order: logo, level, climb, bridge, boss, reprise, cleared, credits."])
kit = song.track(1)
bass = song.track(2, "pip_stairs", "triangle, the octave-jumping bass, ZAP under each note",
                  params={"e3": 44, "r": 62}, level=124)
lead = song.track(3, "pip_pulse", "the theme", level=104, pan=64, send1=40, send2=26)
arp = song.track(4, "pip_pwm", "sixteenths under the theme, held chords in the credits",
                 params={"r": 52}, level=101, pan=80, send1=36, send2=24)
stab = song.track(5, "pip_triad", "the chord on the backbeat, SHAPE locking its quality",
                  params={"r": 72}, level=103, pan=48, send1=34, send2=30)
perc = song.track(6, "pip_noise", "register noise: the sweeps and a second snare", params={"r": 40},
                  level=91, pan=58)
wave = song.track(7, "pip_wave", "the end-title melody", params={"e2": 64}, level=96, pan=72, send1=44, send2=32)
spark = song.track(8, "pip_pulse", "LEAP (X2 4), an octave above the theme",
                   params={"x2": 4, "r": 56}, level=85, pan=40, send1=48, send2=20)

# TRIAD reads SHAPE as its chord quality (h1's five: major, minor, sus, root and fifth, octaves): a lock on the step is
# the chord symbol the chip player would have had above the staff
MAJOR, MINOR, FIFTH = 10, 34, 90


def tune(*bars: "tuple[int, float, str, int]", bars_: int | None = None) -> Clip:
    """a line bar by bar: each bar is (step, length, note, velocity) tuples; bars_ when the line rests in a bar"""
    return notes([(b, s, ln, v, n) for b, bar in enumerate(bars) for s, ln, n, v in bar], bars_)


def arps(chords, vel: int = 84, octave: int = 0) -> Clip:
    """a bar a chord: sixteenths through its tones, the upper four an octave up (the chip's own tremolo)"""
    cells = []
    for b, tones in enumerate(chords):
        m = [midi(n) + octave for n in tones]
        for s in range(BAR):
            k = s % (2 * len(m))
            n = (m[k % len(m)] + (12 if k >= len(m) else 0))
            cells.append((b, s, 0.9, vel if s % 4 == 0 else vel - 14, name(n)))
    return notes(cells)


def chord_on(chords, steps=(6, 14), vel: int = 96, len_: float = 0.6) -> Clip:
    """each chord struck on these steps of its bar, TRIAD turning one note into the chord; the bar's quality locked"""
    c = tune(*[[(s, len_, ch[2], vel) for s in steps] for ch in chords])
    for b, ch in enumerate(chords):
        for s in steps:
            c = c.lock(b * BAR + s, "e1", ch[3])
    return c


# the harmony, a bar a chord: (bass root, the arp's tones, TRIAD's note, TRIAD's quality)
F = ("F2", ("F4", "A4", "C5"), "F4", MAJOR)
Dm = ("D2", ("D4", "F4", "A4"), "D4", MINOR)
Bb = ("Bb1", ("D4", "F4", "Bb4"), "Bb4", MAJOR)
C = ("C2", ("E4", "G4", "C5"), "C4", MAJOR)
Gm = ("G1", ("G3", "Bb3", "D4"), "G3", MINOR)
Am = ("A1", ("C#4", "E4", "G4"), "C#4", MINOR)
CLIMB = [Bb, C, F, Dm]
BOSS = [Dm, Bb, Gm, Am]
CRED = [Bb, Gm, ("Eb2", ("G3", "Bb3", "Eb4"), "Eb4", MAJOR), F]
CRED2 = [("C2", ("Eb4", "G4", "C5"), "C4", MINOR), CRED[2], Bb, F]
CRED3 = [CRED[2], F, Bb, Bb]

# ---- the bass: the triangle's octave jumps -----------------------------------------------------------------------
PUMP = [(0, 0, 1.9, 116), (2, 0, 0.9, 72), (4, 12, 1.9, 98), (6, 0, 0.9, 72),
        (8, 0, 1.9, 112), (10, 7, 0.9, 78), (12, 12, 1.9, 96), (14, 7, 1.9, 88)]
DRIVE = [(0, 0, 0.9, 118), (2, 0, 0.9, 88), (4, 12, 0.9, 100), (6, 0, 0.9, 88),
         (8, 0, 0.9, 118), (10, 0, 0.9, 88), (12, 7, 0.9, 100), (14, 12, 0.9, 92)]
WALK = [(0, 0, 1.9, 114), (3, 12, 0.9, 92), (4, 7, 1.9, 100), (8, 0, 1.9, 112), (11, 3, 0.9, 84),
        (12, 0, 3.5, 96)]                                   # (the third in it: a lift at the bar's end)
HOLD_F = line((("F2", [(0, 0, 7.5, 118, 0)]),))             # one struck, held note under the fanfare


def bass_line(chords, fig=PUMP) -> Clip:
    return line((ch[0], [(s, iv, ln, v, 0) for s, iv, ln, v in fig]) for ch in chords)


# ---- the theme ---------------------------------------------------------------------------------------------------
LOGO = tune([(0, 1, "C5", 100), (1, 1, "F5", 112), (2, 1, "A5", 116), (3, 1, "C6", 120), (4, 8, "F5", 116)],
            [(0, 2, "A5", 108), (2, 2, "F5", 100), (4, 6, "C6", 112)],
            [(0, 1, "Bb5", 106), (1, 1, "C6", 110), (2, 1, "D6", 114), (3, 1, "F6", 120), (4, 12, "Bb5", 110)],
            [(0, 12, "C6", 102)], bars_=4)

A1 = tune([(0, 2, "C5", 104), (3, 1, "A4", 84), (4, 3, "F5", 112), (8, 2, "E5", 96), (11, 1, "F5", 92),
           (12, 2, "C5", 88), (15, 1, "A4", 80)],
          [(1, 3, "A4", 100), (5, 2, "D5", 104), (7, 4, "F5", 110), (12, 3, "E5", 98)],
          [(0, 2, "D5", 100), (2, 2, "Bb4", 88), (4, 3, "F5", 110), (8, 2, "D5", 96), (10, 1, "F5", 92),
           (12, 3, "Bb4", 86)],
          [(0, 2, "E5", 104), (2, 3, "G5", 110), (6, 1, "F5", 92), (7, 2, "E5", 96), (10, 2, "D5", 92),
           (12, 4, "C5", 86)])

A2 = tune([(0, 2, "C5", 104), (3, 1, "A4", 84), (4, 3, "F5", 112), (8, 2, "E5", 96), (11, 1, "F5", 92),
           (12, 2, "C5", 88), (15, 1, "A4", 80)],
          [(1, 3, "A4", 100), (5, 2, "D5", 104), (7, 4, "F5", 110), (12, 3, "E5", 98)],
          [(0, 2, "D5", 100), (2, 2, "Bb4", 88), (4, 3, "D5", 104), (8, 4, "C5", 100), (12, 2, "Bb4", 88),
           (14, 2, "A4", 86)],
          [(0, 3, "G4", 100), (4, 2, "A4", 96), (6, 2, "Bb4", 100), (8, 2, "C5", 104), (11, 1, "D5", 96),
           (12, 4, "F5", 110)])

CLIMB_L = tune(*[[(s, 1, n, 104 if s % 4 == 0 else 90) for s, n in
                  zip(range(0, 16, 2), (a, b, c, d, c, b, a, b))]
                 for a, b, c, d in (("F5", "D5", "Bb4", "F4"), ("G5", "E5", "C5", "G4"),
                                    ("A5", "F5", "C5", "A4"), ("A5", "F5", "D5", "A4"))])

BRIDGE = tune([(0, 4, "A4", 100), (6, 2, "D5", 96), (8, 4, "F5", 108), (13, 2, "E5", 92)],
              [(0, 3, "D5", 100), (4, 2, "Bb4", 88), (6, 4, "F5", 106), (11, 1, "G5", 96), (12, 2, "F5", 100)],
              [(0, 4, "G4", 96), (6, 2, "Bb4", 88), (8, 4, "D5", 104), (13, 2, "C5", 92)],
              [(0, 6, "A4", 100), (7, 2, "C#5", 96), (9, 4, "E5", 108), (13, 2, "G5", 100)])

BRIDGE2 = tune([(0, 2, "A5", 108), (2, 2, "F5", 100), (4, 3, "D5", 96), (8, 2, "F5", 100), (10, 4, "A4", 94)],
               [(0, 3, "Bb4", 100), (4, 2, "D5", 96), (6, 2, "F5", 100), (8, 4, "Bb5", 110), (13, 2, "A5", 100)],
               [(0, 2, "G5", 104), (2, 2, "E5", 96), (4, 6, "C5", 100), (11, 2, "D5", 96)],
               [(0, 8, "E5", 104), (8, 2, "G5", 100), (10, 2, "E5", 94), (12, 4, "C5", 96)])

BOSS_L = tune([(0, 1, "D5", 114), (2, 1, "D5", 94), (4, 1, "F5", 110), (5, 1, "E5", 94), (6, 2, "D5", 106),
               (8, 1, "A4", 94), (10, 1, "D5", 102), (12, 1, "F5", 110), (14, 1, "A5", 114)],
              [(0, 1, "D5", 114), (2, 1, "D5", 94), (4, 1, "F5", 110), (5, 1, "E5", 94), (6, 2, "D5", 106),
               (8, 1, "A4", 94), (10, 1, "C5", 102), (12, 1, "E5", 110), (14, 1, "G5", 114)],
              [(0, 1, "Bb4", 110), (2, 1, "D5", 98), (4, 1, "F5", 110), (6, 1, "Bb5", 116), (8, 1, "A5", 110),
               (10, 1, "F5", 98), (12, 1, "D5", 102), (14, 1, "Bb4", 94)],
              [(0, 2, "A5", 112), (2, 1, "G5", 98), (4, 1, "E5", 102), (6, 1, "C#5", 106), (8, 2, "A4", 102),
               (10, 1, "C#5", 98), (12, 2, "E5", 106), (14, 2, "G5", 110)])

# the credits' melody, on the WAVE algorithm: longer notes, room between them
CRED_L = [tune([(0, 4, "F5", 100), (5, 2, "D5", 88), (8, 4, "Bb4", 92), (13, 2, "D5", 90)],
               [(0, 4, "G5", 100), (5, 2, "F5", 90), (8, 6, "D5", 94)],
               [(0, 4, "Eb5", 102), (5, 2, "G5", 96), (8, 4, "Bb5", 104), (13, 2, "G5", 92)],
               [(0, 6, "F5", 104), (7, 2, "A5", 98), (10, 4, "C6", 106)]),
          tune([(0, 4, "Eb5", 100), (5, 2, "C5", 88), (8, 6, "G5", 100)],
               [(0, 4, "Bb4", 94), (5, 2, "G5", 92), (8, 4, "Bb5", 102)],
               [(0, 4, "F5", 100), (5, 2, "D5", 88), (8, 6, "Bb4", 92)],
               [(0, 8, "A4", 96), (9, 2, "C5", 90), (12, 4, "F5", 100)]),
          tune([(0, 4, "G5", 100), (5, 2, "Eb5", 90), (8, 8, "Bb5", 102)],
               [(0, 4, "A5", 102), (5, 2, "F5", 94), (8, 6, "C5", 92)],
               [(0, 6, "D5", 98), (7, 2, "F5", 96), (10, 6, "Bb5", 104)],
               [(0, 12, "F5", 96)], bars_=4)]

# ---- the kit: Wire, a bar to a line ------------------------------------------------------------------------------
L_KIT = drums(4, s1="x.......x.......", s2="....x.......x...", s3="x.x.x.x.x.x.x.x.", s9="..o...o...o...o.")
L_FILL = drums(4, s1="x.......x......." * 3 + "x.......x.......", s2="....x.......x..." * 3 + "....x.......x...",
               s3="x.x.x.x.x.x.x.x." * 3 + "x.x.x.x.x.x.x.x.",
               s6="................" * 3 + "............x.x.", s7="................" * 3 + "..............x.",
               s9="..o...o...o...o." * 3 + "..o...o...o...o.")
CLIMB_K = drums(4, s1="x...x...x...x...", s2="....x.......x...", s3="xxxxxxxxxxxxxxxx",
                s9="..g...g...g...g.", s6="................" * 3 + "........x.x.x.x.",
                s7="................" * 3 + "..........x.x.x.")
THIN_K = drums(4, s3="x...x...x...x...", s5="....g.......g...", s9="..o...o...o...o.")
BR_K = drums(4, s1="x.......x.......", s2="....x.......x...", s3="x.x.x.x.x.x.x.x.", s5="....g.......g...")
BOSS_K = drums(4, s1="x...x...x...x...", s2="....x.......x...", s3="xxxxxxxxxxxxxxxx", s4="..x...x...x...x.")
LOGO_K = drums(4, s4="x...............", s1="x...............", s3="....x.......x...", s11="........x.......")

# ---- the paragraphs ----------------------------------------------------------------------------------------------
P = {}
P["logo"] = song.part("logo", 4, {kit: LOGO_K, bass: HOLD_F, lead: LOGO,
                                  stab: tune([(0, 2, "F4", 112), (4, 2, "C5", 108), (8, 2, "A4", 104),
                                              (12, 4, "F4", 110)]).lock(0, "e1", MAJOR).lock(4, "e1", MAJOR)
                                  .lock(8, "e1", MAJOR).lock(12, "e1", MAJOR),
                                  spark: arps([("C5", "F5", "A5")], vel=96)},
                         about="the fanfare: TRIAD's chord, the pulse's run, the crash")
P["level1"] = song.part("level", 4, {kit: L_KIT, bass: bass_line([F, Dm, Bb, C]), lead: A1,
                                     arp: arps([ch[1] for ch in (F, Dm, Bb, C)]),
                                     stab: chord_on([F, Dm, Bb, C])},
                        about="the theme's call, the triangle jumping octaves")
P["level2"] = song.part("level", 4, {kit: L_KIT, bass: bass_line([F, Dm, Bb, F]), lead: A2,
                                     arp: arps([ch[1] for ch in (F, Dm, Bb, F)])},
                        about="the answer, home on F")
P["level3"] = song.part("level", 4, {kit: L_FILL, bass: bass_line([F, Dm, Bb, C]), lead: A1,
                                     arp: arps([ch[1] for ch in (F, Dm, Bb, C)]),
                                     stab: chord_on([F, Dm, Bb, C])},
                        about="the call again, into the climb")
P["climb"] = song.part("climb", 4, {kit: CLIMB_K, bass: bass_line(CLIMB, DRIVE), lead: CLIMB_L,
                                    arp: arps([ch[1] for ch in CLIMB], octave=12),
                                    perc: tune([(s, 0.3, name(57 + 3 * i), 72 + 4 * i) for i, s in
                                                enumerate(range(8, 16)) if s > 8] + [(8, 0.4, ("A3", "C6"), 104)],
                                               bars_=4),     # (step 9: the sweep's first noise under the hit, one chord)
                                    stab: chord_on([Bb, C, F, Dm])},
                         about="the sequence stepping up, the noise sweeping under it")
P["bridge1"] = song.part("bridge", 4, {kit: THIN_K, bass: bass_line([Dm, Bb, Gm, Am]), lead: BRIDGE},
                         about="the relative minor, thin: hats, rim, the lead answering itself")
P["bridge2"] = song.part("bridge", 4, {kit: BR_K, bass: bass_line([Dm, Bb, C, C], WALK), lead: BRIDGE2,
                                       stab: chord_on([Dm, Bb, C, C])},
                         about="the answer with the full kit under it, back to C")
P["boss1"] = song.part("boss", 4, {kit: BOSS_K, bass: bass_line(BOSS, DRIVE), lead: BOSS_L,
                                   arp: arps([ch[1] for ch in BOSS]),
                                   stab: chord_on(BOSS),
                                   perc: drums(4, s2="....x.......x...", s5="x.......x.......")},
                        about="D minor: the ostinato, chromatic hats, the hook in the low register")
P["boss2"] = song.part("boss", 4, {kit: BOSS_K, bass: bass_line(BOSS, DRIVE), lead: BOSS_L,
                                   arp: arps([ch[1] for ch in BOSS]),
                                   stab: chord_on(BOSS),
                                   perc: drums(4, s2="....x.......x...", s5="x.......x.......")},
                        about="the second half of the fight, the same players")
P["boss3"] = song.part("boss", 4, {kit: BOSS_K, bass: bass_line(BOSS, DRIVE), lead: BOSS_L,
                                   arp: arps([ch[1] for ch in BOSS]),
                                   stab: chord_on(BOSS),
                                   perc: drums(4, s2="x...x...x...x...", s5="....x.......x...")},
                        about="the kit syncopated, a second snare on the noise")
P["boss4"] = song.part("boss", 4, {kit: BOSS_K, bass: bass_line(BOSS, DRIVE), lead: BOSS_L,
                                   arp: arps([ch[1] for ch in BOSS]),
                                   stab: chord_on(BOSS),
                                   perc: drums(4, s6="x.x.x.x.x.x.x.x.", s7="x.x.x.x.x.x.x.x.")},
                        about="tom rolls under the fight's last bars")
P["reprise1"] = song.part("reprise", 4, {kit: L_FILL, bass: bass_line([F, Dm, Bb, C]), lead: A1,
                                         arp: arps([ch[1] for ch in (F, Dm, Bb, C)]),
                                         stab: chord_on([F, Dm, Bb, C]),
                                         spark: tune([(0, 0.5, "C6", 82), (4, 0.5, "F6", 80), (8, 0.5, "E6", 78),
                                                      (12, 0.5, "C6", 82)],
                                                     [(0, 0.5, "A5", 80), (4, 0.5, "C6", 82), (8, 0.5, "D6", 80),
                                                      (12, 0.5, "A5", 78)],
                                                     [(0, 0.5, "D6", 80), (4, 0.5, "F6", 78), (8, 0.5, "Bb5", 82),
                                                      (12, 0.5, "D6", 80)],
                                                     [(0, 0.5, "E6", 80), (4, 0.5, "G6", 78), (8, 0.5, "E6", 80),
                                                      (12, 0.5, "C6", 82)])},
                          about="the theme full again, LEAP sparkling an octave over it")
P["reprise2"] = song.part("reprise", 4, {kit: L_FILL, bass: bass_line([F, Dm, Bb, F]), lead: A2,
                                         arp: arps([ch[1] for ch in (F, Dm, Bb, F)]),
                                         spark: tune([(0, 0.5, "G5", 84), (4, 0.5, "A5", 82), (8, 0.5, "Bb5", 84),
                                                      (12, 0.5, "A5", 80)],
                                                     [(0, 0.5, "F5", 80), (4, 0.5, "A5", 82), (8, 0.5, "C6", 84),
                                                      (12, 0.5, "A5", 80)],
                                                     [(0, 0.5, "Bb5", 84), (4, 0.5, "D6", 82), (8, 0.5, "F6", 80),
                                                      (12, 0.5, "D6", 82)],
                                                     [(0, 0.5, "C6", 84), (4, 0.5, "A5", 82), (8, 0.5, "F5", 80),
                                                      (12, 0.5, "A5", 84)])},
                          about="home on F, the sparkle closing on the chord")
P["cleared"] = song.part("cleared", 4, {kit: LOGO_K, bass: HOLD_F, lead: LOGO,
                                        stab: chord_on([F, Bb, C, F], steps=(0, 8), vel=110, len_=3),
                                        perc: tune([(s, 0.3, name(55 + 4 * i), 80 + 6 * i) for i, s in
                                                    enumerate(range(4, 16))], bars_=4)},
                          about="the cadence: the fanfare returns, the chord struck, the noise sweeping up")
P["credits1"] = song.part("credits", 4, {kit: THIN_K, wave: CRED_L[0], arp: held([ch[1] for ch in CRED]),
                                         stab: chord_on(CRED, steps=(4,), vel=84, len_=1)},
                           about="Bb major: PWM holds the chords, the wave sings the end title")
P["credits2"] = song.part("credits", 4, {kit: THIN_K, wave: CRED_L[1], arp: held([ch[1] for ch in CRED2]),
                                         stab: chord_on(CRED, steps=(4,), vel=84, len_=1)},
                           about="the melody's second half, over Cm and Eb")
P["credits3"] = song.part("credits", 4, {kit: THIN_K, wave: CRED_L[2], arp: held([ch[1] for ch in CRED3]),
                                         stab: chord_on(CRED, steps=(4,), vel=84, len_=1),
                                         spark: tune([(0, 0.5, "Bb5", 72), (6, 0.5, "D6", 74), (10, 0.5, "F6", 76)],
                                                     bars_=4)},
                           about="the last line, the sparkle above it, the chord left ringing")

song.order(P["logo"], P["level1"], P["level2"], P["level3"], P["climb"], P["bridge1"], P["bridge2"],
           P["boss1"], P["boss2"], P["boss3"], P["boss4"], P["reprise1"], P["reprise2"],
           P["cleared"], P["credits1"], P["credits2"], P["credits3"])

if __name__ == "__main__":
    song.main()
