# SPDX-License-Identifier: MPL-2.0
"""h1's presets: TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT and ORBIT (docs/superpowers/specs/2026-11-25-h1-engine-design.md
§6; h1 c7734d9, jakehandy/h1, MIT). x = (instrument, algorithm, 0, 0): X1 0 TIDE, 1 KNOT, 2 PIP, 3 LAVA, 4 TURBO,
5 KOI, 6 URCHIN, 7 INK, 8 HAUNT, 9 ORBIT; X2 the algorithm's position. The knobs are the instrument's own, at h1's knob0 as bytes
(round(knob0 x 127 / 100)); the voice path starts from h1's defaults for the instrument, on our scales:

  the amp envelope   h1's ENV (InstParams.env, 0..100): its attack ramp 0.0015 x 2^(0.114 a) s, its decay and
                     release one-poles of 0.02 x 2^(0.08 d) and 0.015 x 2^(0.084 r) s (to 0.1 %: x 6.9), its sustain
                     a share; TIDE (55, 60, 80, 62) -> (66, 114, 102, 114), KNOT (0, 60, 100, 78) -> (6, 114, 127, 127),
                     URCHIN (0, 40, 60, 30) -> (6, 99, 76, 88): a 1.5 ms attack, a 0.184 s decay to 0.1 % (1.27 s), a 0.6
                     sustain and an 0.086 s release to 0.1 % (0.59 s), INK (12, 50, 85, 40) -> (19, 106, 108, 96):
                     3.9 ms, 2.2 s, 0.85 and 1.06 s, HAUNT (64, 60, 85, 80) -> (75, 114, 108, 114): 0.24 s, 3.9 s, 0.85;
                     its release is h1's cut short, 10.9 s of a held drone's voice being TIDE's 3.9 here, as ORBIT's 6.8 is:
                     (34, 60, 85, 72) -> (43, 114, 108, 114)
  the sends          h1's echo and space (InstParams.fx[0], [2]) onto FX1 (the delay) and FX2 (the reverb), x 1.27
  the LFO            h1's has depth 0: none. HAUNT's has not (a drift of DREAD, 0.11 on the knob at 0.11 Hz), and is left
                     out: a knob that moves has the kernel make its knobs' part again every block
TIDE's filter is ours (app/dsp/h1/tide.c): GLOW's default is the cutoff at 66 (h1's 70 Hz x 2^(7.3 x 70/127) =
1.14 kHz), a 12 dB low-pass as h1's state-variable one, its HALO default near Q 1.2 (res 38), its key tracking 1/30
octave a semitone (TP_KTRK 51), and its bloom (the filter 1.3 octaves under, opening over about a second after the
note) the filter envelope: the cutoff 19 lower, the envelope +1.3 octaves at velocity 100 (fenv 80), a 1.5 s attack
(101), held. Each algorithm's own filter moves are approximated where they were static or a single sweep: SUN an octave
up, ABYSS 0.8 down, STORM's extra Q, COMET's sweep down from 3.2 octaves (and no bloom: h1's COMET cancels it);
STORM's wandering cutoff and FOG's key tracking are not kept (the ear page judges them: the plan's Task 5);
ECLIPSE's band-pass mix is the lp+bp filter type and AURORA's moving cutoff the wave LFO (their presets, after void:
docs/superpowers/specs/2026-11-25-lpbp-filter-and-one-sine-design.md §3). KNOT and PIP have no filter of their own, and
neither do their presets (OPEN: lib's default lp24 at 127 is not open, 2026-11-26). LAVA and TURBO
keep their own filters in their kernels, and KOI its SINK (h1's water, inside each voice), so their presets are OPEN
too. URCHIN has no filter at all -- none its knobs drive and none that is its timbre (the design's §5) -- so its eight
are OPEN as well. INK's own state-variable filter is gone with its cutoff and Q (app/dsp/h1/ink.c): PRESS offsets the
track's cutoff instead, and the bloom and the key tracking became the presets' filter envelope and key tracking, so the
five algorithms that ran through it take the track's lp24 -- its cutoff, the bloom's shape, the key tracking -- and
the three h1 bypassed it for (FLUTE, WHISTLE, THEREMIN) are OPEN. HAUNT's filters are its timbre and stay in its kernel (the
wind at the note's pitch, CHOIR's two formants, DEPTH's low-pass), so its presets are OPEN. ORBIT's stay in its kernel too (SWEEP's, which SPIN and each voice's own ticks
turn, and NEBULA's at the note's pitch), so its presets are OPEN.

The owner's ear round of TIDE as h1 plays it against these (build/h1-tide-fit/, 2026-11-25): comet, sun, storm and
abyss heard the same; moon, eclipse and aurora different, both worth keeping (ours stay; h1's want the band-pass mix
and the moving cutoff a shared filter layer would give); fog different and neither kept: its
preset is gone and FOG left X2 too, the list closing up before the engine shipped (COMET 5, ABYSS 6; X2 maps each
position to h1's own algorithm: app/dsp/h1/tide.c TIDE_HIDX)."""
from lib import P

TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT, ORBIT = range(10)
MOON, SUN, ECLIPSE, AURORA, STORM, COMET, ABYSS = range(7)      # X2's positions (FOG gone: the list closed up)
PURE, BELL, GLASS, ORGAN, GONG, BOX, CHIME, VOID = range(8)
PULSE, STAIRS, PWM, TRIAD, LEAP, WAVE, NOISE, DUO = range(8)
MOLTEN, ACID, SQUARE, GROWL, REED, HOLLOW, SHRED, QUAKE, HOOVER = range(9)
CRUISE, KEYS, SLAP, BRASS, MALL, LEAD, ARCADE, NIGHT = range(8)
PAN, TONGUE, KALIMBA, MARIMBA, DROPS, GAMELAN, BOWL, RAIN = range(8)
# URCHIN's X2, h1's own order; prefixed because keys, bass and brass name TURBO's and LAVA's positions above
U_KEYS, U_BELL, U_BASS, U_BRASS, U_ORGAN, U_GLASS, U_METAL, U_CHAOS = range(8)
# INK's X2, h1's own order; prefixed because reed names LAVA's position and brush, flute, whistle and theremin name
# other things here
INK_BRUSH, INK_REED, INK_FLUTE, INK_ERHU, INK_WHISTLE, INK_THEREMIN, INK_FUZZ, INK_GLITCH = range(8)
SEANCE, CRYPT, WRAITH, STATIC, CHOIR, H_BELLS, H_DEEP, H_VOID = range(8)      # HAUNT's X2, h1's own order
NEBULA, O_DRIFT, PULSAR, O_COMET, QUASAR, O_RADIO, O_WARP, O_HOLE = range(8)        # ORBIT's X2, h1's own order

TK = dict(glow=70, halo=32, drift=44, surge=38)                 # TIDE's knob0 55 25 35 30
KK = dict(bloom=44, ring=76, twist=15, warp=0)                  # KNOT's knob0 35 60 12 0
TAMP = (66, 114, 102, 114)
KAMP = (6, 114, 127, 120)                                       # (release: h1's 9.7 s is past our 10 s envelope's end in the
                                                                # gates' 12 s; its partials ring down by themselves)
TSEND = (25, 57)                                                # echo 20, space 45
KSEND = (15, 48)                                                # echo 12, space 38
PK = dict(shape=44, wobble=25, zap=64, crunch=0)                # PIP's knob0 35 20 50 0
PAMP = (6, 91, 89, 82)                                          # PIP's ENV (0, 30, 70, 22), as TAMP's rules
PSEND = (28, 15)                                                # echo 22, space 12
PCHAR = ("crush", 0, 64, 127)                                   # CRUNCH is the Character amount (h1's post, design §5):
                                                                # crush at 0 is transparent, so the knob works from here
                                                                # (and off: synth.c char_prep skips it, as h1 does)
OPEN = ("dynamic", 127, 0, 64, 64)                              # no filter: h1's KNOT and PIP have none (and lib's
                                                                # open lp24 still ran on every voice, shaving C3 at 14 kHz)
LK = dict(fold=44, heat=64, lean=0, sub=38)                     # LAVA's knob0 35 50 0 30
LAMP = (6, 110, 102, 88)                                       # LAVA's ENV 0 55 80 30
LSEND = (0, 13)                                                # echo 0, space 10
UK = dict(chorus=57, tape=25, glare=70, drive=32)               # TURBO's knob0 45 20 55 25
UAMP = (10, 112, 89, 106)                                       # TURBO's ENV (4, 58, 70, 52), as TAMP's rules
USEND = (30, 51)                                                # echo 24, space 40
KOIK = dict(mallet=64, ripple=38, linger=64, sink=10)            # KOI's knob0 50 30 50 8
KOIAMP = KAMP                                                   # KOI's ENV is KNOT's (0, 60, 100, 78), and so is the
                                                                # reason for the release: its partials ring down by
                                                                # themselves
KOISEND = (28, 58)                                              # echo 22, space 46
URK = dict(ratio=25, depth=57, fuzz=10, tail=57)                # URCHIN's knob0 20 45 8 45
URAMP = (6, 99, 76, 88)                                         # URCHIN's ENV (0, 40, 60, 30), as TAMP's rules
URSEND = (23, 25)                                               # echo 18, space 20
BLOOM = (101, 64, 127, 114)                                     # the filter envelope: a 1.5 s rise, held
INKK = dict(slide=44, shake=38, press=64, dry=13)               # INK's knob0 35 30 50 10
INKAMP = (19, 106, 108, 96)                                     # INK's ENV (12, 50, 85, 40), as TAMP's rules
INKSEND = (28, 38)                                              # echo 22, space 30
INK_BLOOM = (0, 81, 0, 114)                                     # the bloom's shape: down over 0.35 s (h1's 1/7 s)

HK = dict(fog=44, dread=38, shiver=25, depth=38)                # HAUNT's knob0 35 30 20 30
HAMP = (75, 114, 108, 114)                                      # HAUNT's ENV (64, 60, 85, 80), as TAMP's rules; the release TIDE's
HSEND = (43, 99)                                                # echo 34, space 78

OK = dict(sweep=70, spin=38, shimmer=44, gravity=19)            # ORBIT's knob0 55 30 35 15
OAMP = (43, 114, 108, 114)                                      # ORBIT's ENV (34, 60, 85, 72), as TAMP's rules; the release TIDE's
OKEYS = (6, 107, 58, 88)                                        # ...and played as keys: struck, a second's release
OSEND = (38, 84)                                                # echo 30, space 66


def tide(name, role, algo, cut=47, res=38, fenv=80, fadsr=BLOOM, octave=0, volume=100, genres=(),
         ftype="lp12", lfo=None):
    P(name, role, "h1", knobs=TK, volume=volume, amp=TAMP, fenv=fadsr, filter=(ftype, cut, res, fenv, 51),
      sends=TSEND, x=(TIDE, algo, 0, 0), octave=octave, genres=genres, lfo=lfo)


def pip(name, role, algo, octave=0, volume=100, char=PCHAR, genres=()):
    P(name, role, "h1", knobs=PK, volume=volume, amp=PAMP, filter=OPEN, sends=PSEND, char=char, x=(PIP, algo, 0, 0),
      octave=octave, genres=genres)


def lava(name, role, algo, octave=0, volume=100, genres=()):
    # LAVA's filter is part of its kernel. OPEN bypasses the track filter.
    P(name, role, "h1", knobs=LK, volume=volume, amp=LAMP, filter=OPEN, sends=LSEND,
      x=(LAVA, algo, 0, 0), octave=octave, genres=genres)


def turbo(name, role, algo, octave=0, volume=100, genres=(), **knobs):
    # TURBO's filter is part of its kernel (the pluck, DRIVE before it, GLARE also the FM index). OPEN bypasses ours.
    P(name, role, "h1", knobs={**UK, **knobs}, volume=volume, amp=UAMP, filter=OPEN, sends=USEND,
      x=(TURBO, algo, 0, 0), octave=octave, genres=genres)


def koi(name, role, algo, octave=0, volume=100, genres=(), second=None, **knobs):
    # KOI has no filter a home knob drives; its SINK (h1's water) runs inside each voice. OPEN bypasses ours.
    P(name, role, "h1", knobs={**KOIK, **knobs}, volume=volume, amp=KOIAMP, filter=OPEN, sends=KOISEND,
      x=(KOI, algo, 0, 0), octave=octave, genres=genres, second=second)


def urchin(name, role, algo, octave=0, volume=100, genres=(), **knobs):
    # URCHIN has no filter: none its knobs drive and none that is its timbre (the design's §5). OPEN bypasses ours.
    P(name, role, "h1", knobs={**URK, **knobs}, volume=volume, amp=URAMP, filter=OPEN, sends=URSEND,
      x=(URCHIN, algo, 0, 0), octave=octave, genres=genres)


def ink(name, role, algo, octave=0, volume=100, genres=(), second=None, open=False, res=38, **knobs):
    # INK's state-variable filter is gone (app/dsp/h1/ink.c): the five algorithms that ran through it take the track's
    # one -- its cutoff 83 (h1's 2.47 kHz at the default PRESS), res 38, the bloom as the filter envelope (77, +1.2
    # octaves) and the key tracking 95 (h1's 1/16 octave a semitone) -- and the three h1 bypassed it for are OPEN
    # (`lo = x`), as LAVA's and TURBO's are.
    f = OPEN if open else ("lp24", 83, res, 77, 95)
    P(name, role, "h1", knobs={**INKK, **knobs}, volume=volume, amp=INKAMP, fenv=INK_BLOOM, filter=f, sends=INKSEND,
      x=(INK, algo, 0, 0), octave=octave, genres=genres, second=second)


def haunt(name, role, algo, octave=0, volume=100, genres=(), second=None, **knobs):
    # HAUNT's wind, formants and low-pass are its timbre and run inside each voice. OPEN bypasses the track filter.
    P(name, role, "h1", knobs={**HK, **knobs}, volume=volume, amp=HAMP, filter=OPEN, sends=HSEND,
      x=(HAUNT, algo, 0, 0), octave=octave, genres=genres, second=second)


def orbit(name, role, algo, octave=0, volume=100, genres=(), second=None, amp=OAMP, **knobs):
    # ORBIT's filters are SWEEP's, turned by SPIN and by each voice's own ticks, and NEBULA's at the note's pitch: they run
    # inside each voice. OPEN bypasses the track filter.
    P(name, role, "h1", knobs={**OK, **knobs}, volume=volume, amp=amp, filter=OPEN, sends=OSEND,
      x=(ORBIT, algo, 0, 0), octave=octave, genres=genres, second=second)


def knot(name, role, algo, octave=0, genres=()):
    P(name, role, "h1", knobs=KK, volume=100, amp=KAMP, filter=OPEN, sends=KSEND, x=(KNOT, algo, 0, 0),
      octave=octave, genres=genres)


# TIDE: its sound in a new project first (an h1 track starts on TIDE's MOON)
tide("moon", "pad", MOON, octave=1, genres=("ambient", "chillwave", "synthwave"))
tide("sun", "pad", SUN, cut=62, genres=("chillwave", "dreampop"))
tide("storm", "pad", STORM, res=72, volume=110, genres=("synthwave", "darkwave"))
tide("comet", "fx", COMET, cut=66, fenv=102, fadsr=(0, 114, 0, 114), genres=("ambient", "trance"))
tide("abyss", "bass", ABYSS, cut=35, octave=0, genres=("ambient", "darkwave"))
# KNOT
knot("pure", "bell", PURE, genres=("ambient", "lofi"))
knot("knot bell", "bell", BELL, genres=("ambient", "minimal"))
knot("glass", "bell", GLASS, genres=("lofi", "idm"))
knot("knot organ", "keys", ORGAN, genres=("vaporwave", "lofi"))
knot("gong", "fx", GONG, octave=1, genres=("ambient",))
knot("box", "bell", BOX, genres=("lofi", "idm"))
knot("chime", "bell", CHIME, genres=("ambient", "minimal"))
knot("void", "pad", VOID, octave=1, genres=("ambient", "vaporwave"))
# TIDE again, after void here (the table groups h1 by instrument: gen_presets.py ordered): ECLIPSE on the lp+bp filter (h1's band-pass
# mix, lo + (bp - lo) * 0.6), AURORA's wandering cutoff as the track's wave LFO, a free-running sine on the cutoff
# (speed 32 = 0.316 Hz by synth.c lfo_hz, h1's 0.31; amount 68 = +-0.55 octave, h1's +0.5 x its sine; one phase for
# the track, h1's one per voice)
tide("eclipse", "pad", ECLIPSE, ftype="lpbp", genres=("ambient",))
tide("aurora", "pad", AURORA, lfo=("wave", 32, 68, "filter free", 0, 1), genres=("ambient", "chillwave"))
# PIP (X1 2), appended after aurora: one preset an algorithm, "pip" before each name (pulse, wave and noise name other
# things here), its filter open, h1's defaults on our scales; CRUNCH (E4) is the crush Character's amount
pip("pip pulse", "lead", PULSE, genres=("chiptune",))
pip("pip stairs", "bass", STAIRS, genres=("chiptune",))
pip("pip pwm", "lead", PWM, genres=("chiptune", "synthpop"))
pip("pip triad", "chord", TRIAD, genres=("chiptune",))
pip("pip wave", "lead", WAVE, genres=("chiptune",))
pip("pip noise", "drum", NOISE, genres=("chiptune",))
# LEAP and DUO stay on X2 only (the design's §6: an algorithm that twins another ships as an X2 position): at PIP's
# defaults the preset gate found LEAP 0.6 dB from pip pulse (the same pulse, an octave blip only at the note's first
# 32 ms) and DUO 2.1 dB from it (TWIN wants 3.0); an earlier measure had found them twins too, 1.41


# LAVA (X1 3), appended after PIP.
lava("lava molten", "bass", MOLTEN, genres=("dnb", "techno"))
# ACID stays on X2: 2.5 dB from GROWL in the preset gate. Keep GROWL as the preset.
lava("lava square", "bass", SQUARE, genres=("techno", "minimal"))
lava("lava growl", "bass", GROWL, genres=("dnb", "dubstep"))
lava("lava reed", "bass", REED, genres=("techno", "synthwave"))
lava("lava hollow", "bass", HOLLOW, genres=("techno", "minimal"))
lava("lava shred", "bass", SHRED, genres=("dnb", "dubstep"))
lava("lava quake", "bass", QUAKE, genres=("dubstep", "dnb"))
# +2 octaves clears HOOVER's low-end gate as a lead.
lava("lava hoover", "lead", HOOVER, octave=2, genres=("rave", "dnb"))


# TURBO (X1 4), appended after LAVA: one preset an algorithm ("turbo" before a name that names another thing here;
# cruise and arcade are free, and "turbo cruise", "turbo arcade" would pass lib's 11 characters)
turbo("cruise", "pad", CRUISE, genres=("synthwave", "synthpop"))
turbo("turbo keys", "keys", KEYS, genres=("citypop", "funk"))
turbo("turbo slap", "bass", SLAP, genres=("citypop", "funk", "disco"))
# At the defaults BRASS was only 2.0 dB from cruise (TWIN wants 3.0). Soft Brass below uses a darker filter and
# a slower attack to separate the two.
turbo("turbo mall", "pad", MALL, genres=("vaporwave", "citypop"))
turbo("turbo lead", "lead", LEAD, genres=("synthwave", "synthpop"))
turbo("arcade", "lead", ARCADE, genres=("chiptune", "synthwave"))
turbo("turbo night", "bell", NIGHT, octave=-1, glare=57, genres=("citypop", "synthpop"))


# KOI (X1 5), appended after TURBO: one preset an algorithm ("koi" before a name that names a thing here or is h1's
# own word for it: drops, bowl, rain; handpan, tongue drum, kalimba, marimba and gamelan are free)
koi("handpan", "bell", PAN, genres=("ambient", "chillwave"))
koi("tongue drum", "bell", TONGUE, genres=("ambient", "lofi"))
koi("kalimba", "pluck", KALIMBA, genres=("lofi", "chillwave"))
koi("marimba", "pluck", MARIMBA, genres=("minimal", "house"))
koi("koi drops", "fx", DROPS, genres=("idm", "lofi"))
koi("gamelan", "bell", GAMELAN, genres=("ambient", "minimal"))
koi("koi bowl", "pad", BOWL, genres=("ambient",), second="bell")
koi("koi rain", "fx", RAIN, genres=("ambient", "idm"))


# URCHIN (X1 6), appended after KOI: one preset an algorithm ("urchin" before a name that names a thing here: keys,
# bell, bass; brass stack, organ stack, crystal, metal gear and chaos are free, where "urchin brass", "urchin organ",
# "urchin glass" and "urchin metal" are 12 characters and lib refuses 12)
urchin("urchin keys", "keys", U_KEYS, genres=("citypop", "funk"))
urchin("urchin bell", "bell", U_BELL, genres=("ambient", "minimal"))
urchin("urchin bass", "bass", U_BASS, genres=("house", "techno"))
urchin("brass stack", "brass", U_BRASS, genres=("funk", "disco"))
urchin("organ stack", "keys", U_ORGAN, genres=("vaporwave", "lofi"))
urchin("crystal", "bell", U_GLASS, genres=("ambient", "chillwave"))
urchin("metal gear", "bell", U_METAL, genres=("idm", "techno"))
urchin("chaos", "fx", U_CHAOS, genres=("idm",))


# INK (X1 7), appended after URCHIN: one preset an algorithm, h1's own order ("ink" before a name that names other
# things here: brush, reed, flute, erhu, whistle, fuzz, glitch; theremin is free, where "ink theremin" is 12 characters
# and lib refuses 12). The five that ran through h1's filter take the track's; FLUTE, WHISTLE and THEREMIN are OPEN.
# REED and FUZZ leave INK's default PRESS: at 64 the gate had reed 1.53 dB from brush and fuzz 2.13 (a TWIN wants 3.0),
# so reed's 44 takes its cutoff down (a darker reed) and fuzz's 100 up (brighter, more driven) -- 4.02 and 5.65 dB.
ink("ink brush", "lead", INK_BRUSH, genres=("ambient", "chillwave"))
ink("ink reed", "lead", INK_REED, res=60, press=44, genres=("lofi", "ambient"))
ink("ink flute", "lead", INK_FLUTE, open=True, genres=("ambient", "minimal"))
ink("ink erhu", "lead", INK_ERHU, genres=("ambient", "darkwave"), second="strings")
ink("ink whistle", "lead", INK_WHISTLE, open=True, genres=("ambient", "chillwave"))
ink("theremin", "pad", INK_THEREMIN, open=True, genres=("ambient", "synthwave"), second="lead")
ink("ink fuzz", "lead", INK_FUZZ, press=100, genres=("idm", "darkwave"))
ink("ink glitch", "fx", INK_GLITCH, genres=("idm", "techno"))


# HAUNT (X1 8), after INK: one preset an algorithm, h1's own order ("haunt" before a name that names other things here).
# CRYPT, STATIC, BELLS and DEEP sound under the note played, and the gate has too much of them below 150 Hz: they are an
# octave up, DEEP (two under) two, and crypt's DEPTH, one more octave below, is at 10. STATIC was quiet: 120.
haunt("seance", "pad", SEANCE, genres=("ambient", "darkwave"))
haunt("crypt", "pad", CRYPT, octave=1, depth=10, genres=("ambient", "darkwave"))
haunt("wraith", "lead", WRAITH, genres=("ambient", "darkwave"))
haunt("static", "fx", STATIC, octave=1, volume=120, genres=("ambient", "idm"))
haunt("haunt choir", "pad", CHOIR, genres=("ambient", "vaporwave"))
haunt("haunt bells", "bell", H_BELLS, octave=1, genres=("ambient", "minimal"))
haunt("haunt deep", "pad", H_DEEP, octave=2, genres=("ambient", "techno"))
haunt("haunt void", "fx", H_VOID, genres=("ambient", "idm"))

# ORBIT (X1 9), after HAUNT, h1's own order ("orbit" before a name that names other things here). WARP has none: its saws
# climb an octave a turn, so nothing it plays holds a note.
orbit("nebula", "pad", NEBULA, genres=("ambient", "dreampop"))
orbit("orbit drift", "pad", O_DRIFT, sweep=84, spin=48, shimmer=64, genres=("ambient", "synthwave"), second="strings")
orbit("pulsar", "pad", PULSAR, volume=120, spin=60, genres=("techno", "trance"))
orbit("orbit comet", "bass", O_COMET, octave=-2, volume=118, amp=OKEYS, sweep=50, shimmer=0, gravity=0, genres=("techno", "synthwave"))
orbit("quasar", "keys", QUASAR, volume=120, amp=OKEYS, sweep=20, shimmer=16, gravity=0, genres=("ambient", "idm"))
orbit("orbit radio", "keys", O_RADIO, volume=120, amp=OKEYS, sweep=76, spin=10, shimmer=20, gravity=0, genres=("lofi", "vaporwave"))
orbit("orbit hole", "bass", O_HOLE, octave=-1, shimmer=0, genres=("ambient", "darkwave"))


# Chord sounds; in the table each is with its instrument's. The comments give the Tartan reference and the
# Strum shape (roll 0) or intervals to sequence. The track keeps its player when a sound loads. See docs/upstream/h1-chords.md.
SNAP = (0, 70, 0, 50)

# Lo-fi Stab / m7. The Sun setting, with the track filter doing the work.
P("sun stab", "stab", "h1", knobs=dict(TK, drift=0, surge=0), x=(TIDE, SUN, 0, 0),
  amp=(0, 95, 0, 95), fenv=SNAP, filter=("lp12", 39, 0, 80, 64), sends=(0, 18), genres=("lofi", "house"))
# Glass Chime / add9. Each note has its own FM attack.
P("cut glass", "bell", "h1", knobs=dict(ratio=22, depth=38, fuzz=0, tail=51), x=(URCHIN, U_GLASS, 0, 0),
  amp=(0, 78, 0, 75), filter=("lp12", 104, 4, 64, 64), sends=(0, 34), genres=("ambient", "idm"))
# Music Box / maj7. BOX sounds an octave up.
P("pinwheel", "bell", "h1", knobs=dict(bloom=30, ring=56, twist=4, warp=6), x=(KNOT, BOX, 0, 0),
  volume=122, amp=(0, 76, 0, 74), filter=OPEN, sends=(0, 35), genres=("lofi", "minimal"))

# Plucky Lead / 7. Open the filter much further than Sun Stab at the front of the note.
P("snap lead", "pluck", "h1", knobs=dict(TK, drift=5, surge=0), x=(TIDE, SUN, 0, 0),
  amp=(0, 97, 0, 97), fenv=SNAP, filter=("lp12", 46, 0, 115, 64), sends=(14, 18), genres=("house", "synthpop"))
# Chord Keys / maj7. The short tine dies away before the body.
P("velvet keys", "keys", "h1", knobs=dict(ratio=46, depth=91, fuzz=0, tail=51), x=(URCHIN, U_KEYS, 0, 0),
  volume=119, amp=(0, 99, 0, 99), fenv=SNAP, filter=("lp12", 76, 12, 97, 64), sends=(9, 36),
  genres=("lofi", "citypop"))
# Poly Brass / sus4 with octave. Let the scoop lead into a swell.
P("soft brass", "brass", "h1", knobs=dict(chorus=28, tape=6, glare=92, drive=14), x=(TURBO, BRASS, 0, 0),
  volume=122, amp=(72, 64, 127, 99), fenv=SNAP, filter=("lp12", 39, 15, 94, 64), sends=(0, 32),
  genres=("synthpop", "funk"))
# Pulse Stab / 7. Narrow pulse, no pitch sweep, short enough for the offbeats.
P("pocket stab", "stab", "h1", knobs=dict(PK, shape=29, wobble=0), x=(PIP, PULSE, 0, 0), char=PCHAR,
  amp=(0, 83, 0, 83), fenv=SNAP, filter=("lp12", 25, 15, 103, 64), sends=(0, 14), genres=("house", "minimal"))
# FM Bell / 6/9. A longer, rounder strike than Cut Glass.
P("tin bell", "bell", "h1", knobs=dict(ratio=34, depth=42, fuzz=0, tail=69), x=(URCHIN, U_BELL, 0, 0),
  amp=(0, 105, 0, 105), filter=("lp12", 83, 0, 64, 64), sends=(0, 32), genres=("ambient", "minimal"))
# Acid Chord / a fourth (Tartan compresses the fifth). Two notes through a resonant sweep.
P("sour pair", "lead", "h1", knobs=dict(TK, drift=0, surge=0), x=(TIDE, COMET, 0, 0),
  volume=107, amp=(0, 92, 0, 92), fenv=SNAP, filter=("lp12", 17, 75, 97, 64), sends=(18, 18),
  genres=("acid", "techno"), second="stab")
# Filter Run / minor with octave. Sweep down to the bottom of the cutoff range.
P("duck dive", "fx", "h1", knobs=dict(TK, drift=0, surge=0), x=(TIDE, STORM, 0, 0),
  volume=126, amp=(40, 64, 127, 81), fenv=(0, 78, 0, 50), filter=("lp12", 0, 50, 116, 64), sends=(0, 22),
  genres=("minimal", "techno"))
