#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Shallows: downtempo in D minor at 98, on h1's KOI -- a kalimba hook, a handpan answering, rain in the breakdown.

Organic electronica, the Bonobo end of it: a plucked ostinato carries the tune, a struck instrument answers it slowly,
a soft pad and a round bass hold the floor, and a dusty kit leans back. KOI plays the three things that are struck;
everything that holds a chord is another engine's, so KOI's voices stay few and short.

  T1  Velvet kit       a round kick, the snare on 2 and 4, dusty hats, the shaker; the conga in the lift
  T2  e-bass (hybrid)  the bass, mono: the root, a push before beat 3, a walk into the next chord
  T3  wide pad (pulse) the pad, carry: three voices for the whole song, each chord a voice-led step from the last
  T4  kalimba (KOI)    the hook: seven plucks a bar, LINGER short so it stays a pluck, MALLET a little harder
  T5  handpan (KOI)    the answer: the D kurd scale's own notes, two or three a phrase, every other bar
  T6  gamelan (KOI)    the bells over the lift and the last groove: a high answer in the hook's second and fourth bars
  T7  koi rain (KOI)   the breakdown's rain: keys held, so it keeps landing (see RAIN below)
  T8  koi bowl (KOI)   one low strike at the top of the intro and of the breakdown

SINK, KOI's own water, is the song's one gesture, locked note by note: the hook surfaces in the intro (64 down to 10)
and sinks again in the outro (10 up to 64, and softer), climbs out of the breakdown in the rise (48 down to 10), and the
breakdown's handpan and rain play from under the water as it clears. SINK darkens and also bends a note down as it rings
(by SINK squared, 5 semitones at 127), so 64 is the deepest it goes here: a tape-like sag, not a detuned one. The
presets leave the filter open; nothing else darkens them.

KOI's cost (about 5 % of a block a voice on the FM-1) is kept down by short notes and releases: at most seven KOI voices
sound at once (the last groove), with the pad's three and the bass's one.

Dm9 - Fmaj7 - Cadd9 - Bbmaj7 (i - III - VII - VI), a bar each; the lift turns to Gm9 - Bbmaj7 - Fmaj7 - A7sus and back.
intro 8, groove 8, answer 8, lift 8, breakdown 8, rise 4, all 8, outro 8 (home on Dm9): 60 bars, two and a half
minutes.
Writes shallows.xy; --check renders it with each paragraph's peaks and the tracks' levels under the mix.
Run from anywhere: python3 tools/demos/shallows.py [--check]"""
from songkit import BAR, FX1, FX2, Clip, Slot, Song, drums, midi, name, notes, rest

song = Song("shallows", "Shallows: downtempo on KOI's kalimba and handpan, D minor", 98, project="shallows",
            band="dusty",                                # (its kit: Velvet, round and dusty)
            master={"lo": 62, "hi": 62, "comp": 34, "level": 112},
            about=["KOI's kalimba carries the hook, its handpan answers, its rain falls through the breakdown;",
                   "the wide pad and the e-bass hold the floor under a Velvet kit; SINK surfaces the hook, sinks it."])

kit = song.track(1, None, "Velvet: round and dusty", level=104, send2=10)
bass = song.track(2, "e-bass", "the bass, mono", params={"oct": 2}, vmode="mono", level=98, pan=64, send1=0, send2=4)
pad = song.track(3, "wide pad", "the pad: carry, three voices", vmode="carry", porta=30, r=70, level=92, pan=56,
                 send1=6, send2=60, lowcut=40)
hook = song.track(4, "kalimba", "the hook: short, a pluck", e1=80, e3=44, r=76, level=118, pan=74, send1=34, send2=36)
hpan = song.track(5, "handpan", "the answer", e3=58, r=88, level=127, pan=44, send1=26, send2=52)
bells = song.track(6, "gamelan", "the bells over the lift", e3=50, r=88, level=127, pan=88, send1=40, send2=60)
rain = song.track(7, "koi rain", "the breakdown's drops", e3=90, r=80, level=120, pan=30, send1=44, send2=72)
bowl = song.track(8, "koi bowl", "the low strike", r=100, level=120, pan=64, send1=10, send2=70)
song.track(FX1, None, "FX I: the dotted-eighth echo, dark", fx=Slot("delay", 110, 58, 40, mix=80))
song.track(FX2, None, "FX II: the hall", fx=Slot("hall", 96, 64, 44, mix=80))

# ---- the harmony: the bass's root, the pad's three notes (each a step from the last) ------------------------------
CH = {
    "Dm9":   ("D2", ("F3", "C4", "E4")),
    "Fmaj7": ("F1", ("F3", "A3", "E4")),
    "Cadd9": ("C2", ("E3", "G3", "D4")),
    "Bbma7": ("Bb1", ("F3", "A3", "D4")),
    "Gm9":   ("G1", ("F3", "Bb3", "A4")),
    "A7sus": ("A1", ("E3", "G3", "D4")),
}
A = ["Dm9", "Fmaj7", "Cadd9", "Bbma7"]
L = ["Gm9", "Bbma7", "Fmaj7", "A7sus"]
O = ["Dm9", "Fmaj7", "Cadd9", "Bbma7", "Dm9", "Fmaj7", "Bbma7", "Dm9"]    # (the outro: home at the end)


def pads(chords, vel: int = 70, level=None) -> Clip:
    """a chord a bar, held into the next (carry takes the voices on without a new attack, so a velocity after the
    first changes nothing: the pad's dynamics are its level, locked on each chord, one value or one a bar)"""
    c = notes([(b, 0, 16.25, vel, CH[c][1]) for b, c in enumerate(chords)], len(chords))
    if level is not None:
        for b in range(len(chords)):
            c = c.lock(b * BAR, "level", level if isinstance(level, int) else level[b])
    return c


# ---- the bass: a long root, a push on the 'and' of 2, the fifth, a step into the next root -----------------------
def bassline(chords, busy: bool = True) -> Clip:
    cells = []
    n = len(chords)
    for b, c in enumerate(chords):
        r = midi(CH[c][0])
        nxt = midi(CH[chords[(b + 1) % n]][0])
        cells.append((b, 0, 5.0, 118, name(r)))
        cells.append((b, 6, 1.5, 96, name(r)))
        if busy:
            cells.append((b, 10, 1.5, 100, name(r + 7)))
            cells.append((b, 12, 0.75, 78, name(r + 12)))
        else:
            cells.append((b, 10, 3.0, 100, name(r + 7)))
        step = nxt + (2 if nxt < r else -2) if abs(nxt - r) > 2 else r     # (a whole step into the next root)
        cells.append((b, 14, 1.5, 92, name(step)))
    return notes(cells, n)


def bass_long(chords, vel: int = 100, fade: int = 0, skip: int = 0) -> Clip:
    """one long root a chord from bar `skip` on, `fade` softer every bar"""
    return notes([(b, 0, 15.0, vel - fade * b, CH[c][0]) for b, c in enumerate(chords) if b >= skip], len(chords))


# ---- the hook: seven plucks a bar, 3 + 3 + 2 then the eighths; the top note moves with the chord ----------------
HOOK_A = [  # (step, note, velocity) a bar, over Dm9 Fmaj7 Cadd9 Bbmaj7
    [(0, "D5", 104), (3, "A4", 80), (6, "E5", 94), (8, "F5", 98), (10, "A4", 74), (12, "E5", 86), (14, "C5", 80)],
    [(0, "C5", 100), (3, "A4", 80), (6, "E5", 92), (8, "F5", 98), (10, "A4", 74), (12, "G5", 90), (14, "E5", 80)],
    [(0, "D5", 102), (3, "G4", 80), (6, "E5", 94), (8, "G5", 100), (10, "G4", 74), (12, "E5", 86), (14, "D5", 80)],
    [(0, "D5", 100), (3, "F4", 80), (6, "A4", 92), (8, "C5", 96), (10, "F4", 74), (12, "A4", 84), (14, "E5", 88)],
]
HOOK_L = [  # over Gm9 Bbmaj7 Fmaj7 A7sus
    [(0, "D5", 104), (3, "Bb4", 80), (6, "F5", 94), (8, "A5", 100), (10, "Bb4", 74), (12, "F5", 86), (14, "D5", 80)],
    [(0, "D5", 100), (3, "A4", 80), (6, "F5", 92), (8, "A5", 98), (10, "A4", 74), (12, "F5", 86), (14, "C5", 80)],
    [(0, "C5", 102), (3, "A4", 80), (6, "E5", 94), (8, "G5", 100), (10, "A4", 74), (12, "E5", 86), (14, "C5", 80)],
    [(0, "D5", 104), (3, "A4", 80), (6, "E5", 94), (8, "G5", 98), (10, "E5", 80), (12, "D5", 88), (14, "E5", 92)],
]


def hook_clip(fig, bars: int = 4, sink=None, fade: float = 0.0) -> Clip:
    """the figure over `bars` bars (round again past its own); sink(i, of): a lock on each note's SINK, or None; fade:
    the share of its velocity the last note has lost (0: none)"""
    cells = [(b, s, 2.0 if s < 6 else 1.5, v, n) for b in range(bars) for s, n, v in fig[b % len(fig)]]
    cells = [(b, s, ln, round(v * (1 - fade * i / (len(cells) - 1))), n) for i, (b, s, ln, v, n) in enumerate(cells)]
    c = notes(cells, bars)
    if sink:
        for i, (b, s, *_rest) in enumerate(cells):
            c = c.lock(b * BAR + s, "e4", sink(i, len(cells)))
    return c


HOOK_A2 = HOOK_A[:3] + [  # (the fourth bar climbing into the next round: the sixteenths at the end)
    [(0, "D5", 100), (3, "F4", 80), (6, "A4", 92), (8, "C5", 96), (10, "F4", 74), (12, "A4", 80), (13, "C5", 84),
     (14, "D5", 90), (15, "E5", 96)]]
HOOK = hook_clip(HOOK_A).then(hook_clip(HOOK_A2))
HOOK_LIFT = hook_clip(HOOK_L)
SURFACE = hook_clip(HOOK_A, 8, lambda i, n: round(10 + 54 * (1 - i / (n - 1)) ** 2))    # (the intro: surfacing)
HOOK_END = [HOOK_A[0], HOOK_A[1], HOOK_A[2], HOOK_A[3], HOOK_A[0], HOOK_A[1], HOOK_A[3],
            [(0, "D5", 96), (6, "A4", 72), (8, "F5", 80), (14, "E5", 64)]]      # (the last bar: four, on Dm9)
SINKING = hook_clip(HOOK_END, 8, lambda i, n: round(10 + 54 * (i / (n - 1)) ** 2), fade=0.35)   # (the outro)
RISE = hook_clip(HOOK_A, 4, lambda i, n: round(10 + 38 * (1 - i / (n - 1)) ** 2))         # (out of the breakdown)

# ---- the handpan: the D kurd's notes (D3 A3 Bb3 C4 D4 E4 F4 G4 A4), an answer in the bars the hook breathes ------
PAN_A = notes([(1, 2, 2, 96, "A3"), (1, 6, 2, 84, "D4"), (1, 10, 4, 92, "F4"),
               (3, 2, 2, 94, "G4"), (3, 6, 2, 82, "E4"), (3, 10, 4, 90, "D4")], 4)
PAN_B = notes([(1, 2, 2, 96, "A3"), (1, 6, 2, 84, "D4"), (1, 10, 4, 94, "A4"),
               (3, 2, 2, 94, "G4"), (3, 6, 2, 84, "F4"), (3, 9, 1, 76, "E4"), (3, 10, 4, 92, "C4")], 4)
PAN_LIFT = notes([(1, 2, 2, 94, "Bb3"), (1, 6, 2, 84, "D4"), (1, 10, 4, 92, "F4"),
                  (3, 2, 2, 94, "E4"), (3, 6, 2, 84, "D4"), (3, 10, 4, 90, "A3")], 4)
# the breakdown: the handpan alone with the pad, slower, from under the water (SINK 44, clearing to 24)
PAN_DEEP = (notes([(0, 0, 4, 98, "D3"), (0, 6, 2, 80, "A3"), (0, 10, 4, 88, "C4"),
                   (2, 0, 4, 96, "Bb3"), (2, 6, 2, 80, "D4"), (2, 10, 4, 86, "F4"),
                   (4, 0, 4, 96, "A3"), (4, 6, 2, 80, "E4"), (4, 10, 4, 86, "G4"),
                   (6, 0, 4, 94, "D4"), (6, 8, 8, 84, "A3")], 8))
for _s, _v in ((0, 44), (6, 42), (10, 40), (32, 38), (38, 36), (42, 34), (64, 32), (70, 30), (74, 28),
               (96, 26), (104, 24)):
    PAN_DEEP = PAN_DEEP.lock(_s, "e4", _v)                    # (the water clearing a little each phrase)

# ---- the gamelan: a high answer in the hook's second and fourth bars ------------------------------------------------
GONG_A = notes([(1, 4, 2, 84, "A5"), (1, 8, 4, 80, "E5"), (3, 4, 2, 84, "F5"), (3, 8, 4, 82, "D5")], 4)
GONG_L = notes([(1, 4, 2, 84, "A5"), (1, 8, 4, 80, "F5"), (3, 4, 2, 84, "G5"), (3, 8, 4, 82, "E5")], 4)

# ---- the rain and the bowl ------------------------------------------------------------------------------------------
# The rain is held: a RAIN key keeps landing while it is down, on its own pitch and the octaves and twelfth over it, so
# the key is D5, in all four of the breakdown's chords (its twelfth, A6, too). RIPPLE sets how thick the drops fall and
# SINK how deep under the water (a voice's own, locked as its key goes down): sparse and deep for two bars, thick for
# four with a second key on A5 joining in the middle, sparse again for the last two, the water clearing all the while
# (SINK 20 down to 4; it also bends a note down, (SINK / 127)^2 x 5 semitones, so 20 is 12 cents at most).
RAIN_KEYS = [(0, 0, 32, 88, "D5", 20, 10),            # (bar, step, len, vel, key, SINK, RIPPLE)
             (2, 0, 64, 96, "D5", 14, 64),
             (3, 8, 24, 80, "A5", 10, 44),
             (6, 0, 31, 82, "D5", 4, 0)]              # (lifted a step before the rise: its last drops ring over it)


def rain_held() -> Clip:
    c = notes([k[:5] for k in RAIN_KEYS], 8)
    for b, st, _l, _v, _n, sink, ripple in RAIN_KEYS:
        c = c.lock(b * BAR + st, "e4", sink).lock(b * BAR + st, "e2", ripple)
    return c


RAIN = rain_held()
BOWL = notes([(0, 0, 16.0, 96, "D3")], 8)
BOWL_END = notes([(7, 0, 16.0, 90, "D3")], 8)                     # (the outro's last bar)
PAN_END = notes([(5, 10, 4, 80, "A3"), (6, 10, 4, 84, "C4"), (7, 0, 8, 92, "D3"), (7, 6, 8, 70, "A3")], 8)

# ---- the kit (Velvet: 1 kick, 2 snare, 3 hat, 4 open hat, 5 clap, 8 conga, 9 shaker) ------------------------------
GROOVE = dict(s1="x.........x.....", s2="....x.......x...", s3="x.o.x.o.x.o.x.o.", s9="..g...g...g...g.")
GROOVE_K = drums(4, **GROOVE)
FILL_K = drums(4, **{
    "s1": "x.........x....." * 3 + "x.........x.....",
    "s2": "....x.......x..." * 3 + "....x.......x.gx",
    "s3": "x.o.x.o.x.o.x.o." * 3 + "x.o.x.o.x.......",
    "s4": "." * 48 + "............o...",
    "s9": "..g...g...g...g." * 4})
LIFT_K = drums(4, s8="......g...g..g..", s4="..............o.", **GROOVE)
RISE_K = drums(4, s1="x.......x.......", s9="g.g.g.g.g.g.g.g." * 3 + "gggggggggggggggg",
               s2="." * 56 + "....x.x.")
ALL_K = FILL_K + drums(4, s8="......g...g..g..")
OUTRO_K = drums(4, s1="x.........x.....", s3="x...x...x...x...", s9="..g...g...g...g.").then(rest(4))
INTRO_K = drums(4, s9="." * 48 + "..g...g...g.g.g.")

# ---- the paragraphs ------------------------------------------------------------------------------------------------
intro = song.part("intro", 8, {pad: pads(A * 2, 64), hook: SURFACE, bowl: BOWL, kit: INTRO_K},
                  about="the pad and the hook, surfacing: SINK 64 down to 10 note by note; the bowl's low D")
groove = song.part("groove", 8, {kit: GROOVE_K, bass: bassline(A), pad: pads(A), hook: HOOK},
                   about="the kit and the bass under the hook")
answer = song.part("answer", 8, {kit: FILL_K, bass: bassline(A), pad: pads(A), hook: HOOK, hpan: PAN_A.then(PAN_B)},
                   about="the handpan answers in the bars the hook breathes")
lift = song.part("lift", 8, {kit: LIFT_K, bass: bassline(L), pad: pads(L, 74), hook: HOOK_LIFT, hpan: PAN_LIFT,
                             bells: GONG_L},
                 about="Gm9 - Bbmaj7 - Fmaj7 - A7sus: the gamelan over it, the conga in")
brk = song.part("breakdown", 8, {bass: bass_long(A * 2, 84, skip=4), pad: pads(A * 2, 64, level=82), hpan: PAN_DEEP,
                                 rain: RAIN, bowl: BOWL},
                about="the kit and the hook out: rain, the handpan under the water, the bowl; the bass from bar 5")
rise = song.part("rise", 4, {kit: RISE_K, bass: bassline(A, busy=False), pad: pads(A), hook: RISE},
                 about="the hook comes back up through the water, the shaker builds")
full = song.part("all", 8, {kit: ALL_K, bass: bassline(A), pad: pads(A, 74, level=98), hook: HOOK, hpan: PAN_B,
                            bells: GONG_A},
                 about="everything: the hook, the handpan, the gamelan's answer")
outro = song.part("outro", 8, {kit: OUTRO_K, bass: bass_long(O, 100, fade=6), hook: SINKING, hpan: PAN_END,
                               pad: pads(O, level=[92, 90, 88, 86, 82, 78, 72, 66]), bowl: BOWL_END},
                  about="the hook sinks back under (SINK 10 up to 64), the kit gone after four bars, home on Dm9")

song.order(intro, groove, answer, lift, brk, rise, full, outro)

if __name__ == "__main__":
    song.main()
