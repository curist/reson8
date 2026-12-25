#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Rubber & squelch: the bass spike's two presets (record 45) in their own paragraphs, with the three hybrid sounds
the owner's invitation round kept (grand's stabs, nylon's picking, trumpet's calls; 2026-11-25), one leading each
paragraph and two only at the peak. Writes rubber_squelch.xy; --check renders it with each paragraph's
peaks. Run from anywhere: python3 tools/demos/rubber_squelch.py [--check]"""
from songkit import Cell, Song, drums, held, line, notes, picking, rest, stabs, voicings

song = Song("rubber_squelch", "Rubber & squelch: the bass spike's two presets in their own paragraphs, A minor", 118,
            project="rubber+sq", band="strings")   # (its kit: Burlap, as the owner heard it on the unit)
kit = song.track(1)
rubber = song.track(2, "rubber", "legato, glide 8")
squelch = song.track(3, "squelch", "legato, glide 10", level=127)   # (on this low line it sits ~8 dB under rubber)
pad = song.track(4, "wide_pad")
# the hybrid's presets sit far under the basses: +4..+5 dB puts stabs and picking ~7 dB under their paragraph, the
# calls ~5
grand = song.track(5, "grand", level=118)
nylon = song.track(6, "nylon", level=118)
trumpet = song.track(7, "trumpet", level=123)

# the kit's sounds by number (1 the kick, 3 the hats)
INTRO = drums(4, s1="x...x...x...x...", s3="..o...o...o...o.")
FULL = drums(4, s1="x...x...x...x...", s2="....x.......x...", s5="....o.......o..g", s3="o.x.o.x.o.x.o.xo",
             s4="." * 62 + "x.")
HATS = drums(4, s3="..o...o...o...o.")


def rubber_fig(minor: bool) -> list[Cell]:
    """record 45's bouncy line, a tie on every long note; a minor bar keeps the b3/b7, a major one takes 3 and 6"""
    m3, m7 = (3, 10) if minor else (4, 9)
    return [(0, 0, .75, 110, 0), (3, 0, .5, 90, 0), (4, 7, 1.25, 110, 0), (5, m7, .75, 100, 5), (7, 12, .5, 90, 0),
            (8, 0, .75, 110, 0), (10, m3, 1.25, 90, 0), (11, 5, 1.25, 100, 4), (12, 7, .75, 110, 0),
            (14, m7, 1.25, 90, 0), (15, 12, 1, 100, 3)]


# squelch: the acid line the owner liked (record 45): accents on the 120s, slides on the ties
ACID = [(0, 0, .5, 120, 0), (2, 0, .5, 80, 0), (3, 12, 1.25, 120, 0), (4, 10, .5, 90, 4), (6, 0, .5, 80, 0),
        (7, 3, 1.25, 120, 0), (8, 5, 1.25, 90, 4), (9, 7, .5, 90, 4), (10, 0, .5, 120, 0), (12, 12, 1.25, 80, 0),
        (13, 10, 1.25, 110, 4), (14, 7, .5, 80, 4), (15, 3, .5, 110, 0)]
ACID2 = [(0, 0, .5, 120, 0), (1, 12, .5, 70, 0), (3, 0, .5, 100, 0), (4, 15, 1.25, 120, 0), (5, 12, .5, 90, 4),
         (7, 10, 1.25, 110, 0), (8, 7, .5, 80, 4), (10, 0, .5, 120, 0), (11, 12, 1.25, 90, 0), (12, 10, .5, 110, 4),
         (14, 7, 1.25, 100, 0), (15, 5, .5, 90, 4)]

PROG = [("A3", True), ("F3", False), ("C4", False), ("G3", False)]      # Am - F - C - G
BRIDGE = [("F3", False), ("G3", False), ("E3", True), ("A3", True)]    # F - G - Em - Am: VI and VII leaning home
PAD = voicings("A3 C4 E4 G4 | F3 A3 C4 E4 | E3 G3 C4 D4 | D3 G3 B3 D4")
PAD_BRIDGE = voicings("F3 A3 C4 E4 | D3 G3 B3 D4 | E3 G3 B3 D4 | A3 C4 E4 G4")
HI = voicings("A4 C5 E5 | A4 C5 F5 | G4 C5 E5 | G4 B4 D5")             # the hybrid's voicings, over the progression
HI_BRIDGE = voicings("A4 C5 F5 | B4 D5 G5 | B4 E5 G5 | C5 E5 A5")
# the peak's stabs: Am in every bar (the score that went to the unit asked for Am, F, Am7, Am but left the pattern at
# the host's default one bar; the owner heard and kept this)
HI_TRADE = voicings("A4 C5 E5 | A4 C5 E5 | A4 C5 E5 | A4 C5 E5")

R_PROG = line((r, rubber_fig(m)) for r, m in PROG)
R_TRADE = line((r, rubber_fig(m)) for r, m in PROG[:2]).then(rest(2))   # rubber's two bars of the trade
R_BRIDGE = line((r, rubber_fig(m)) for r, m in BRIDGE)
S_ACID = line(("A3", f) for f in (ACID, ACID, ACID, ACID2))
S_SECOND = line(("A3", f) for f in (ACID, ACID2, ACID, ACID2))
S_TRADE = rest(2).then(line(("A3", f) for f in (ACID, ACID2)))         # squelch's answer
P_PROG = held(PAD)
P_DRONE = held(voicings("A3 C4 E4 B4 | A3 C4 E4 B4"), every=2, len_=31.5, vel=64)
P_BRIDGE = held(PAD_BRIDGE)
CALLS = notes([(1, 8, 2, 95, "A4"), (1, 10, 2, 95, "C5"), (1, 12, 4, 105, "E5"),       # rising after rubber's pair,
               (3, 8, 2, 95, "G4"), (3, 10, 6, 100, "A4")], bars=4)                    # falling after squelch's

intro = song.part("intro", 4, {kit: INTRO, pad: P_PROG}, mute=[rubber, squelch],
                  about="the pad's progression, the kit's hats and kick")
verse = song.part("rubber", 8, {kit: FULL, rubber: R_PROG, pad: P_PROG, grand: stabs(HI)}, mute=[squelch],
                  about="rubber's tied line over Am - F - C - G, the full kit, grand's offbeat stabs")
acid = song.part("squelch", 8, {kit: FULL, squelch: S_ACID, pad: P_DRONE}, mute=[rubber],
                 about="squelch's acid line over an Am drone, the full kit")
brk = song.part("break", 4, {kit: HATS, rubber: R_PROG, pad: P_PROG, nylon: picking(HI)}, mute=[squelch],
                about="rubber and the pad, the kick out, nylon picking the chords")
trade = song.part("trade", 8, {kit: FULL, rubber: R_TRADE, squelch: S_TRADE, pad: P_PROG, trumpet: CALLS},
                  about="rubber two bars, squelch two: call and answer, trumpet calling after each")
outro = song.part("outro", 4, {kit: HATS, squelch: S_SECOND}, mute=[rubber, pad],
                  about="squelch's second line, the hats, then the end")
bridge = song.part("bridge", 4, {kit: HATS, rubber: R_BRIDGE, pad: P_BRIDGE, nylon: picking(HI_BRIDGE)},
                   mute=[squelch], about="rubber over F - G - Em - Am, the pad, nylon, the hats")
lift = song.part("lift", 4, {kit: FULL, rubber: R_BRIDGE, pad: P_BRIDGE, grand: stabs(HI_BRIDGE)}, mute=[squelch],
                 about="the bridge again with the full kit, grand's stabs where nylon was")
# the peak's squelch: its answer under rubber's call too (the owner filled the trade's rest with it on the unit,
# 2026-12-07; here only at the peak, so the trade and the way down keep their call and answer)
peak = song.part("peak", 4, {kit: FULL, rubber: R_TRADE, squelch: S_SECOND, pad: P_PROG, grand: stabs(HI_TRADE),
                             trumpet: CALLS},
                 about="the trade with squelch under rubber's call too, the pad, grand's Am stabs and the trumpet")
letgo = song.part("let go", 4, {kit: FULL, rubber: R_TRADE, squelch: S_TRADE, pad: P_PROG, trumpet: CALLS},
                  about="the trumpet alone over the trade and the pad: the way down to the outro")
song.order(intro, verse, acid, brk, trade, bridge, lift, peak, letgo, outro)

if __name__ == "__main__":
    song.main()
