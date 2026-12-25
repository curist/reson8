#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Long exposure: deep house in A minor, 122 BPM, the MOD track holding the long moves a DJ makes by hand.

The loop is one four-bar turn, Am9 - Fmaj9 - Cmaj9 - G6/9, and the song is that turn left open: what changes over it is
filters and sends, drawn on the MOD track a bar a step, so a move runs across paragraphs while their scenes play the
same MOD pattern, and starts over where a scene picks another.

  T1  Velvet kit      the round long kick, the offbeat open hat, a shaker in sixteenths, the clap, a conga
  T2  rubber          the bass: offbeat roots and octaves, around the kick
  T3  dusty keys      the chord stabs, rootless ninths, with a delay of their own
  T4  pm pad          the pad, the chords' top three held
  T5  pm pluck        the hook: an eighth-note line in the pentatonic, through the dotted-eighth delay
  T6  bell            the drop's long top notes
  T8  snap lead       no part: a lead to play over the song
  FX I a dotted-eighth delay, dark, its repeats moving (wobble) and softened (smear) for a richer sound; FX II the plate

The MOD patterns, a bar a step:
  P1 dawn (16)      intro and groove: the whole mix's low-pass opening over the first 8 bars, the pad's and the
                    stabs' filters opening over all 16
  P2 drift (8)      the lift: the hook's brightness and filter swelling and settling over 8 bars; the drums' filter
                    closing in its last two bars, so the breakdown arrives with the kick already muffled
  P3 undertow (16)  breakdown and build: the kick held under the drums' filter, the stabs washed into the plate, then
                    over the build the drums' filter opening, the mix's high-pass rising and, in the last bar, the
                    hook's delay send pushed into the drop
  P4 open (16)      the drop: the high-pass and the send dropped on the one, the stabs' filter breathing over 16 bars,
                    the bass's filter opening in the second half
  P5 dusk (8)       the outro: the whole mix's low-pass closing over 8 bars

Writes long_exposure.xy; --check renders it with each paragraph's peaks and the MOD track's round trip.
Run from anywhere: python3 tools/demos/long_exposure.py [--check]"""
from songkit import (FX1, FX2, Clip, Master, Pump, Slot, Song, drums, held, lane, line, mod_pat, notes, stabs,
                     voicings)

song = Song("long_exposure", "Long exposure: deep house in A minor, the MOD track's long moves", 122,
            project="long_exp", band="dusty",            # (its kit: Velvet, the round long kick)
            about=["One four-bar turn, Am9 - Fmaj9 - Cmaj9 - G6/9, left open: filters and sends move on the MOD track.",
                   "intro, groove, lift, breakdown, build, the drop (16 bars), outro."],
            master=Master(eq=(68, 64, 60), comp=34, pump=Pump(28, "kick", 46, False)))
kit = song.track(1, level=116)
# each knob's own value is where its MOD lane lets go to: the open sound the drop plays
bass = song.track(2, "rubber", "the bass", params={"oct": 2}, res=36, cut=50, level=118, send1=0, send2=4)
# the stabs' release at 96 (~1 s): the preset's 104 (~1.9 s, 2026-12-07) stacked fifteen voices here and the unit's
# guard stepped in twice (77 % of the block)
keys = song.track(3, "dusty keys", "the chord stabs", params={"r": 96}, cut=96, level=92, pan=50, send1=18, send2=34,
                  insert2=Slot("delay", 64, 64, 40, mix=40))
pad = song.track(4, "pm pad", "the pad", e4=103, cut=90, level=74, pan=78, send1=0, send2=50)
hook = song.track(5, "pm pluck", "the hook", e1=74, cut=100, level=94, pan=70, send1=34, send2=22)
bell = song.track(6, "bell", "the drop's top notes", level=72, pan=40, send1=40, send2=60)
song.track(8, "snap lead", "no part of its own: a lead to play over the song")
song.track(FX1, None, "FX I: the dotted-eighth delay", fx=Slot("delay", 110, 58, 46, mix=88,
                                                                 extras=(None, None, 64, 64)))   # (wobble, smear)
song.track(FX2, None, "FX II: the plate", fx=Slot("plate", 84, 70, 40, mix=84))

# ---- the turn ------------------------------------------------------------------------------------------------------
ROOTS = ["A1", "F1", "C2", "G1"]
STABS = voicings("C4 E4 G4 B4 | C4 E4 G4 A4 | B3 D4 E4 G4 | A3 B3 D4 E4")
PAD = voicings("E4 G4 C5 | E4 A4 C5 | E4 G4 B4 | D4 G4 B4")

# the bass: off the kick, the root on the and of one, an octave, the fifth late in the bar
GROOVE_B = [(2, 0, 1.5, 112, 0), (6, 0, .75, 92, 0), (8, 12, .5, 86, 0), (10, 0, 1.5, 108, 0), (13, 7, .75, 94, 0),
            (14, 12, .5, 80, 3)]
DROP_B = [(0, 0, .5, 100, 0), (2, 0, 1.5, 114, 0), (6, 12, .75, 94, 0), (7, 0, .5, 84, 0), (10, 0, 1.5, 110, 0),
          (12, 7, .75, 96, 0), (14, 12, .5, 88, 3), (15, 10, .5, 80, 3)]
BASS = line((r, GROOVE_B) for r in ROOTS)
BASS_DROP = line((r, DROP_B if i % 2 else GROOVE_B) for i, r in enumerate(ROOTS))
BASS_HOLD = held([(r,) for r in ROOTS], len_=14, vel=96)          # (the build: the roots held, the pulse is the kick's)

CHORDS = stabs(STABS, at=(3, 6, 10), vel=(86, 74), len_=1.5)
CHORDS_SPARSE = stabs(STABS, at=(3,), vel=(78, 78), len_=6)           # (the breakdown: one long stab a bar)
PADS = held(PAD, len_=15, vel=64)


def written(*bars) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], len(bars))


# the hook: eighths on the pentatonic, a call over Am9 and Fmaj9, its answer over Cmaj9 and G6/9
HOOK = written([(0, 1, "E5", 104), (3, 1, "C5", 88), (6, 1, "A4", 84), (8, 1, "E5", 98), (10, 1, "G5", 100),
                (13, 2, "E5", 90)],
               [(0, 1, "C5", 96), (3, 1, "A4", 84), (6, 1, "G4", 82), (8, 1, "A4", 92), (11, 1, "C5", 90),
                (14, 2, "E5", 94)],
               [(0, 1, "D5", 100), (3, 1, "B4", 86), (6, 1, "G4", 82), (8, 1, "B4", 94), (10, 1, "D5", 96),
                (13, 2, "E5", 92)],
               [(0, 1, "D5", 98), (3, 1, "B4", 86), (6, 2, "A4", 88), (10, 1, "E5", 96), (12, 1, "D5", 90),
                (14, 2, "B4", 86)])
HOOK_HALF = written([(0, 2, "E5", 92), (8, 1, "E5", 86), (10, 1, "G5", 90)], [(0, 2, "C5", 88), (14, 2, "E5", 86)],
                    [(0, 2, "D5", 90), (8, 1, "B4", 84), (10, 1, "D5", 88)], [(0, 2, "D5", 88), (14, 2, "B4", 84)])
BELL = written([(0, 6, "A5", 80), (8, 4, "B5", 70)], [(0, 10, "G5", 76)], [(0, 6, "E5", 76), (8, 4, "G5", 70)],
               [(0, 12, "D5", 74)])

# ---- the kit: 1 kick, 2 snare, 3 closed hat, 4 open hat, 5 clap, 8 conga, 9 shaker -------------------------------
FOUR = "x...x...x...x..."
INTRO_K = drums(4, s1=FOUR, s4="..o...o...o...o.", s9="g.g.g.g.g.g.g.g.")
MAIN_K = drums(4, s1=FOUR, s4="..x...x...x...x.", s9="ggogggogggogggog", s5="....x.......x...",
               s8="......o...o..o.." * 3 + "......o.o.o.o.oo")
LIFT_K = MAIN_K + drums(4, s3=".g.g.g.g.g.g.g.g")
BREAK_K = drums(4, s1=FOUR, s9="g...g...g...g...")
BUILD_K = drums(4, s1=FOUR, s5="....x.......x...", s4="..o...o...o...o.",
                s2="." * 32 + "o.......o...o..." + "x...x...x.x.xxxx")      # (the roll: its last two bars)
OUTRO_K = drums(4, s1=FOUR, s4="..o...o...o...o.", s9="g.g.g.g.g.g.g.g.")

# ---- the MOD track: a bar a step (16 sixteenths) --------------------------------------------------------------------
BARS = 16
DAWN = mod_pat(16, BARS,
               lane("mst", "mfilt", "slow_end", bars={0: 26, 8: 64}),                 # the mix's low-pass opens
               lane(pad, "cut", "smooth", bars={0: 34, 15: 90}),
               lane(keys, "cut", "smooth", bars={0: 52, 15: 96}))
DRIFT = mod_pat(8, BARS,
                lane(hook, "e1", "smooth", bars={0: 40, 4: 104, 7: 64}),              # the hook's brightness
                lane(hook, "cut", "smooth", bars={0: 70, 4: 112, 7: 88}),
                lane("mst", "dfilt", "slow_start", bars={5: 64, 7: 24}))              # the drums close
UNDERTOW = mod_pat(16, BARS,
                   lane("mst", "dfilt", "slow_start", bars={0: 24, 8: 24, 15: 63}),   # held, then open over the build
                   lane(keys, "send2", "smooth", bars={0: 96, 7: 96, 12: 40}),        # the stabs in the plate
                   lane("mst", "mfilt", "slow_start", bars={8: 64, 15: 92}),          # the build's high-pass
                   lane(hook, "send1", "step", bars={0: 34, 15: 104}))                # the last bar's delay push
OPEN = mod_pat(16, BARS,
               lane("mst", "mfilt", "step", bars={0: 64}),                            # dropped on the one
               lane(hook, "send1", "step", bars={0: 34}),
               lane(keys, "cut", "smooth", bars={0: 80, 7: 110, 15: 88}),             # the stabs breathe
               lane(bass, "cut", "smooth", bars={0: 50, 8: 50, 12: 74, 15: 56}))      # the bass opens late
DUSK = mod_pat(8, BARS,
               lane("mst", "mfilt", "slow_start", bars={0: 64, 7: 20}),               # the mix closes
               lane(pad, "cut", "smooth", bars={0: 90, 7: 40}))

# ---- the paragraphs -----------------------------------------------------------------------------------------------
intro = song.part("intro", 8, {kit: INTRO_K, pad: PADS}, mod=DAWN,
                  about="kick, open hat and shaker under the mix's low-pass; the pad opening")
groove = song.part("groove", 8, {kit: MAIN_K, bass: BASS, keys: CHORDS, pad: PADS}, mod=DAWN,
                   about="the bass and the stabs in, DAWN carrying on: the filters still opening")
lift = song.part("lift", 8, {kit: LIFT_K, bass: BASS, keys: CHORDS, pad: PADS, hook: HOOK}, mod=DRIFT,
                 about="the hook in, its tone swelling; the drums' filter closing in the last two bars")
brk = song.part("break", 8, {kit: BREAK_K, keys: CHORDS_SPARSE, pad: PADS, hook: HOOK_HALF}, mod=UNDERTOW,
                about="the kick muffled, one long stab a bar in the plate, the hook halved")
build = song.part("build", 8, {kit: BUILD_K, bass: BASS_HOLD, keys: CHORDS, pad: PADS, hook: HOOK}, mod=UNDERTOW,
                  about="UNDERTOW carrying on: the drums open, the high-pass rises, the snare rolls, the delay pushed")
drop = song.part("drop", 8, {kit: LIFT_K, bass: BASS_DROP, keys: CHORDS, pad: PADS, hook: HOOK, bell: BELL},
                 mod=OPEN, about="all in, the high-pass dropped on the one; the stabs breathing")
outro = song.part("outro", 8, {kit: OUTRO_K, bass: BASS, pad: PADS, hook: HOOK_HALF}, mod=DUSK,
                  about="the bass, the pad and the hook's echo under the closing low-pass")

song.order(intro, groove, lift, brk, build, (drop, 16), outro)

if __name__ == "__main__":
    song.main()
