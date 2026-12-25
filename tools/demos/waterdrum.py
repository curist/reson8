#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Waterdrum: afro house in G minor, 122 BPM, two of KOI's mallet bodies as the groove's engine.

The marimba plays one three-beat figure over the four-beat bar (3 against 4: it comes round to the downbeat every four
bars, at the turn), the kalimba answers it in triplets (12/8 over the straight floor), and the kit, the bass and a choir
pad sit around the two. The turn is i - VI - iv - VII, Gm9 - Ebmaj9 - Cm9 - F6/9; the grooves before the first drop stay
on G, so the drop is where the harmony opens.

  T1  Velvet kit     the round long kick, a shaker in sixteenths, a conga and the toms as the hand drums, the clap,
                     the open hat on the off-beats in the drops, the snare only in the build's roll
  T2  rubber         the bass: rolling sixteenths around the kick, the root, its octave, the fifth and the seventh
  T3  marimba (KOI)  the ostinato, a pedal G4 between the figure's accents: the accents a hard MALLET, the pedal notes a
                     soft one with SINK locked deep, so they sound like water dripping under the tune
  T4  kalimba (KOI)  the answer: triplet calls in the turn's second and fourth bars, then in the second drop a 12/8
                     ostinato under everything
  T5  vowel pad      the choir: the turn's chords held, rootless, in the drops and the break
  FX I a dotted-eighth delay, dark; FX II the plate

KOI's SINK is the song's water line. It moves per voice, so it is locked per note (the pedal notes sunk, the accents
dry) and drawn on the MOD track a bar a step for the long moves:
  rise (8)      the intro: the kalimba's SINK lifting it out of the water over eight bars
  surface (8)   the groove: the marimba coming up the same way, from deep to dry
  undertow (8)  the build: the marimba sunk again and rising, the mix's high-pass climbing; the kick muffled in its
                first half
  open (16)     the second drop: the high-pass dropped on the one; the kalimba's SINK breathing over 16 bars
  sink (8)      the outro: the marimba going back under, the mix's low-pass closing

Load: KOI costs about 5 % of the block a voice. The presets' release (120) would hold every voice for seconds after its
partials have died, so both tracks' release is r 64 (about 0.1 s) and the notes are written as long as they should
ring: the accents and the kalimba's first of three 3 steps, the pedal and the other two 1.5 (r 34 was tried: a
one-step note was choked dead, 2026-12-09). The choir's release is cut to r 70 and its chords end a step and a half
before the next, so a change never holds six voices. Peak 13 synth voices, the modelled load 72 % at most.

Arrangement (the composer's call): intro 8 (kalimba and shaker, the kick and the hand drums at bar 5), groove 8 (the
bass on G, the marimba surfacing), lift 8 (the clap, the kalimba's answer), drop 16 (the turn, the choir), break 8 (no
kick: the choir, the bass held, the marimba's accents alone and long, the kalimba's melody, the shaker in triplets),
build 8, drop 2 16 (the kalimba's 12/8 ostinato, the marimba's second figure in the second half), outro 8 (the bass
out, the marimba going under, the kick out for the last two bars).
Writes waterdrum.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/waterdrum.py [--check]"""
from songkit import BAR, FX1, FX2, Clip, Master, Pump, Slot, Song, drums, lane, midi, mod_pat, name, notes, voicings

song = Song("waterdrum", "Waterdrum: afro house in G minor, KOI's marimba and kalimba", 122,
            project="waterdrum", band="dusty",            # (its kit: Velvet, the round long kick and a conga)
            groove="swing",
            master=Master(eq=(68, 62, 68), comp=34, pump=Pump(22, "kick", 44, False)),
            about=["Afro house: KOI's marimba playing a three-beat figure over the four-beat bar, the kalimba "
                   "answering in triplets, a rolling bass, a choir pad; Gm9 - Ebmaj9 - Cm9 - F6/9.",
                   "SINK locked per note (the pedal notes under water, the accents dry) and drawn on the MOD track.",
                   "intro, groove, lift, drop (16 bars), break, build, drop 2 (16 bars), outro."])

# the shaker and the hats brighter than Velvet's dusty own (xnoise k1 its tone, k2 its decay; xhat k3 its tone)
kit = song.track(1, level=108, params={"d9.k1": 122, "d9.k2": 10, "d4.k3": 72, "d3.k3": 80})
# (a bass preset sounds two octaves down: oct 2 is the neutral offset, so a written G1 sounds G1)
bass = song.track(2, "rubber", "the bass", params={"oct": 2, "vmode": 1, "r": 40}, level=118, pan=64, send1=0, send2=4)
# KOI's releases cut to about 0.1 s: the preset's 120 holds every voice for seconds after its partials have died
mar = song.track(3, "marimba", "the ostinato", params={"r": 64}, level=122, pan=56, send1=12, send2=24)
kal = song.track(4, "kalimba", "the answer", params={"r": 64}, level=124, pan=78, send1=34, send2=34)
pad = song.track(5, "vowel pad", "the choir", params={"r": 70}, level=96, pan=46, send1=0, send2=52)
song.track(FX1, None, "FX I: a dotted-eighth delay, dark", fx=Slot("delay", 110, 58, 46, mix=80))
song.track(FX2, None, "FX II: the plate", fx=Slot("plate", 84, 70, 40, mix=80))

SWING = 18                                        # the floor's swing (the project's groove type), kit, bass and marimba

# ---- the harmony --------------------------------------------------------------------------------------------------
ROOTS = ["G1", "D#2", "C2", "F1"]                 # Gm9 Ebmaj9 Cm9 F6/9
CHOIR = voicings("D4 F4 A4 | D4 F4 G4 | D4 D#4 G4 | C4 D4 G4")   # (rootless, three voices: the bass has the roots)


def sh(clip: Clip) -> Clip:
    """swung with the floor: a sixteenth a step, the default note length, the groove's amount"""
    return clip.pattern(1, 50, SWING)


# ---- the marimba: a figure of twelve steps (three beats) over the 16-step bar, 3 against 4 ------------------------
# (step in the figure, note, accent?) -- the accents on the dotted eighths, the pedal G4 between them
FIG_A = [(0, "D5", 1), (2, "G4", 0), (3, "A#4", 1), (5, "G4", 0), (6, "C5", 1), (8, "G4", 0), (9, "F5", 1),
         (11, "D5", 0)]
FIG_B = [(0, "F5", 1), (2, "G4", 0), (3, "D5", 1), (5, "G4", 0), (6, "A#4", 1), (8, "G4", 0), (9, "C5", 1),
         (11, "A#4", 0)]
TAIL = [(60, "G5", 1), (62, "F5", 0)]             # the figure five times is 60 steps: the turn's last beat


def marimba(fig, locks: bool = True, accents_only: bool = False, sink: int = 0) -> Clip:
    """the figure five times and the tail over four bars. Accents struck hard (MALLET 104), the pedal soft (MALLET 30)
    and sunk (SINK 92); locks=False leaves SINK to the MOD track; accents_only: the break's, long and sunk by `sink`"""
    cells = [(c * 12 + s, n, a) for c in range(5) for s, n, a in fig] + TAIL
    if accents_only:
        cells = [x for x in cells if x[2]]
    hard, ln = (88, 6) if accents_only else (106, 3)
    ev = [(s // BAR, s % BAR, ln if a else 1.5, hard if a else 66, n) for s, n, a in cells]
    clip = notes(ev, 4)
    for s, _, a in cells:
        clip = clip.lock(s, "e1", 104 if a else 30)
        if locks and not a:
            clip = clip.lock(s, "e4", 92)
        if accents_only:
            clip = clip.lock(s, "e3", 110).lock(s, "e4", sink)
    return sh(clip)


HOOK = marimba(FIG_A)
HOOK_RISE = marimba(FIG_A, locks=False)           # (the MOD track draws its SINK)
HOOK_2 = marimba(FIG_B)
HOOK_BREAK = marimba(FIG_A, accents_only=True, sink=70)

# ---- the kalimba: triplets by nudge (a beat's three: its step, the next +8 ticks, the third step -8) ---------------
TRIP = ((0, 0), (1, 8), (3, -8))


def trips(cells, bars: int = 4, linger: int | None = None, ghost_sink: int = 80) -> Clip:
    """(bar, beat, (n1, n2, n3)) -- a beat in triplets, the first struck hardest, the other two softer and under
    water (SINK ghost_sink); a None in the three rests; (bar, beat, note, len) -- one note on the beat"""
    ev, marks = [], []
    for c in cells:
        b, beat, ns = c[:3]
        if isinstance(ns, str):
            ev.append((b, beat * 4, c[3], 100, ns))
            continue
        for i, ((off, nudge), n) in enumerate(zip(TRIP, ns)):
            if n is None:
                continue
            st = b * BAR + beat * 4 + off
            ev.append((b, beat * 4 + off, 3 if i == 0 else 1.5, 100 if i == 0 else 74, n))
            marks.append((st, nudge, i))
    clip = notes(ev, bars)
    for st, nudge, i in marks:
        if nudge:
            clip = clip.nudge(st, nudge)
        if i:
            clip = clip.lock(st, "e4", ghost_sink)
    if linger is not None:
        for e in clip.notes:
            clip = clip.lock(e.step, "e3", linger)
    return clip


# the answer: the turn's second and fourth bars, after the marimba's call
ANSWER = trips([(1, 2, ("D6", "C6", "A#5")), (1, 3, "G5", 3),
                (3, 2, ("F6", "D6", "C6")), (3, 3, ("D6", "A#5", "G5"))])
# the intro: a rising three on the one and the three, every bar; every fourth bar's second climbs a third higher
RISE = trips([(b, beat, ("A#5", "D6", "F6") if b % 4 == 3 and beat == 2 else ("G5", "A#5", "D6"))
              for b in range(8) for beat in (0, 2)], bars=8, linger=96)
# the second drop's 12/8 ostinato: every beat in three, the first of each a step of the tune
OST = [("D6", "A#5", "G5"), ("C6", "A#5", "G5"), ("D6", "A#5", "G5"), ("F6", "D6", "C6")]
TWELVE = trips([(b, beat, OST[beat] if b % 2 == 0 or beat < 3 else ("G6", "F6", "D6"))
                for b in range(4) for beat in range(4)])
# the break's melody, slow and ringing (LINGER up)
MELODY = trips([(0, 0, "D6", 6), (0, 2, ("C6", "A#5", None)), (1, 0, "G5", 8),
                (2, 0, "F6", 6), (2, 2, ("D6", "C6", None)), (3, 0, "D6", 4), (3, 2, ("A#5", "C6", "D6"))],
               linger=100)

# ---- the bass: the root's figure, (step, semitones, len, vel) ------------------------------------------------------
ROLL_A = [(3, 0, 1, 112), (6, 0, 1, 96), (7, 12, .5, 86), (10, 0, 1.5, 108), (13, 7, 1, 94), (15, 10, .5, 80)]
ROLL_B = [(3, 0, 1, 112), (6, 12, .5, 92), (10, 0, 1, 106), (11, 3, .5, 84), (13, 5, 1, 96), (14, 7, 1, 90)]


def bassline(roots, figs) -> Clip:
    return sh(notes([(b, s, ln, v, name(midi(r) + iv)) for b, (r, f) in enumerate(zip(roots, figs))
                     for s, iv, ln, v in f], len(roots)))


BASS_G = bassline(["G1"] * 4, [ROLL_A, ROLL_B, ROLL_A, ROLL_B])
BASS_TURN = bassline(ROOTS, [ROLL_A, ROLL_A, ROLL_A, ROLL_B])
BASS_HELD = notes([(b, 0, 14, 58, r) for b, r in enumerate(ROOTS)], 4)

# ---- the choir -----------------------------------------------------------------------------------------------------
CHORDS = notes([(b, 0, 14.5, 62, ch) for b, ch in enumerate(CHOIR)], 4)

# ---- the kit: 1 kick, 2 snare, 4 open hat, 5 clap, 6 low tom, 7 high tom, 8 conga, 9 shaker ------------------------
FOUR = "x...x...x...x..."
SHAKE = "ggogggogggogggog"
CONGA = "..o..o....o..o.o" + "...o..o...o.o..o"
TOMS7 = "......g.......o." + "......g...g...o."
TOMS6 = ".........o......" + ".............o.."
INTRO_K = drums(4, s9=SHAKE).then(drums(4, s1=FOUR, s9=SHAKE, s8=CONGA))
GROOVE_K = drums(4, s1=FOUR, s9=SHAKE, s8=CONGA, s4="..g...g...g...g.")
LIFT_K = GROOVE_K + drums(4, s5="....x.......x...", s7=TOMS7)
DROP_K = drums(4, s1=FOUR, s9=SHAKE, s8=CONGA, s4="..o...o...o...o.", s5="....x.......x...", s7=TOMS7, s6=TOMS6)
BREAK_K = drums(4, s8="..o.......o..o..", s7="......g.......g.")
BUILD_K = (drums(4, s1="x.......x.......", s9=SHAKE, s8=CONGA)
           .then(drums(4, s1=FOUR, s9=SHAKE, s8=CONGA, s5="....x.......x...",
                       s2="." * 16 + "o...o...o...o..." + "o.o.o.o.o.o.o.o." + "xxxxxxxxXXXXXXXX")))
OUTRO_K = drums(4, s1=FOUR, s9=SHAKE, s8=CONGA).then(drums(2, s1=FOUR, s9=SHAKE, s8=CONGA)).then(
    drums(2, s9=SHAKE, s8="..o..o....o....."))                                # (the last two bars: the hands alone)
INTRO_K, GROOVE_K, LIFT_K, DROP_K, BUILD_K, OUTRO_K = (sh(c) for c in (INTRO_K, GROOVE_K, LIFT_K, DROP_K, BUILD_K,
                                                                       OUTRO_K))
# the break's shaker in triplets (12/8): no swing, the nudges place it
BREAK_SHAKE = drums(4, s9="og.g")
for _b in range(4):
    for _beat in range(4):
        BREAK_SHAKE = BREAK_SHAKE.nudge(_b * BAR + _beat * 4 + 1, 8).nudge(_b * BAR + _beat * 4 + 3, -8)
BREAK_K = BREAK_K + BREAK_SHAKE

# ---- the MOD track: a bar a step -----------------------------------------------------------------------------------
BARS = 16
RISE_M = mod_pat(8, BARS, lane(kal, "e4", "slow_end", bars={0: 104, 7: 14}))
SURFACE = mod_pat(8, BARS, lane(mar, "e4", "slow_end", bars={0: 110, 7: 10}))
UNDERTOW = mod_pat(8, BARS,
                   lane(mar, "e4", "slow_start", bars={0: 100, 7: 10}),
                   lane("mst", "dfilt", "step", bars={0: 30, 4: 64}),                 # the kick muffled, then open
                   lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 90}))           # the high-pass climbing
OPEN = mod_pat(16, BARS,
               lane("mst", "mfilt", "step", bars={0: 64}),
               lane(kal, "e4", "smooth", bars={0: 10, 4: 50, 8: 10, 12: 50, 15: 10}))
SINK = mod_pat(8, BARS,
               lane(mar, "e4", "slow_start", bars={0: 10, 7: 112}),
               lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 28}))

# ---- the paragraphs ------------------------------------------------------------------------------------------------
intro = song.part("intro", 8, {kit: INTRO_K, kal: RISE}, mod=RISE_M,
                  about="the kalimba rising out of the water, the shaker; the kick and the conga at bar 5")
groove = song.part("groove", 8, {kit: GROOVE_K, bass: BASS_G, mar: HOOK_RISE}, mod=SURFACE,
                   about="the bass on G, the marimba surfacing")
lift = song.part("lift", 8, {kit: LIFT_K, bass: BASS_G, mar: HOOK, kal: ANSWER},
                 about="the clap and the toms, the kalimba answering")
drop = song.part("drop", 16, {kit: DROP_K, bass: BASS_TURN, mar: HOOK, kal: ANSWER, pad: CHORDS},
                 about="the turn, the choir, the open hat")
brk = song.part("break", 8, {kit: BREAK_K, bass: BASS_HELD, mar: HOOK_BREAK, kal: MELODY, pad: CHORDS},
                about="no kick: the choir, the marimba's accents alone and ringing, the kalimba's melody")
build = song.part("build", 8, {kit: BUILD_K, bass: BASS_G, mar: HOOK_RISE, kal: ANSWER}, mod=UNDERTOW,
                  about="the marimba sunk and rising, the high-pass climbing, the snare's roll")
drop2 = song.part("drop 2", 16, {kit: DROP_K, bass: BASS_TURN, mar: HOOK.then(HOOK).then(HOOK_2).then(HOOK_2),
                                 kal: TWELVE, pad: CHORDS}, mod=OPEN,
                  about="the kalimba's 12/8 under it all, the marimba's second figure in the second half")
outro = song.part("outro", 8, {kit: OUTRO_K, mar: HOOK_RISE, kal: ANSWER}, mod=SINK,
                  about="the bass out, the marimba going under, the mix closing; the kick out for the last two bars")

song.order(intro, groove, lift, drop, brk, build, drop2, outro)

if __name__ == "__main__":
    song.main()
