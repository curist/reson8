#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Late Landing: Am - F - C - G at 96, the pad landing a beat behind the bass on every change (record 74).

The pad is attacked once, in bar 1, and plays the whole song on those three voices: carry, the fifth voice mode, takes
each chord's voices into the next with no new attack. The bass states the new root on beat 1; the pad holds the old
chord over it for a beat (a suspension), leaves on beat 2 with the clap and has landed by the kick on 3.

  T1  Linen kit        dry: kick on 1 and 3, clap on 2 and 4, a soft eighth hat; open hats in the return
  T2  pulse bass       short roots, poly, portamento 0; one long root a chord in the break
  T5  wide pad         carry, portamento 40, track scale 4 (a step a beat): chords on beat 2, stretched 8 1/4 beats
  T6  squelch          the acid answer, legato, portamento 0: slides by a 1 1/4 step and a glide trick of 30 %
  FX I a dark quarter echo; FX II the hall

Song: intro 8 (the pad alone, the E octaves closing in to Am), verse 8 (kit and bass), break 8 (the kit out, the acid
in, the wide C and the parallel fall), return 8 (all of it, the landing tighter); the song loops, and the last G folds
into the intro's E octaves. Writes late_landing.xy; --check renders it with each paragraph's peaks, then
plays it on the host and checks the one attack (the pad holds 3 voices at every sixteenth of bars 1-36).
Run from anywhere: python3 tools/demos/late_landing.py [--check]"""
import sys

from songkit import FX1, FX2, Clip, Slot, Song, drums, notes

song = Song("late_landing", "Late Landing: Am - F - C - G, the pad landing a beat late, carry", 96,
            project="late_land", band="parlour",          # (its kit: Linen, short and dry)
            loop=True,                                    # (the fold G -> E octaves needs the loop: record 74 section 5)
            master={"lo": 66, "hi": 60, "comp": 30, "level": 108},
            about=["One attack for the whole song: the pad's three voices carried from chord to chord, each change a",
                   "suspension that resolves a beat late. Am - F - C - G, two bars a chord."])

kit = song.track(1, None, "Linen, dry", level=118, send2=6)
# (a bass preset comes an octave or two down: oct 2 is the neutral offset, so a written A1 sounds A1)
bass = song.track(2, "pulse bass", "short roots, poly, portamento 0", params={"oct": 2},
                  vmode="poly", porta=0, r=30, level=124, pan=64, send1=0, send2=4)
# one attack for the song: the colour is the preset's slow filter envelope and its three detuned oscillators (a
# filter LFO a chord long was tried on the host: the wave at lamt 22 closed the pad to silence around every change)
pad = song.track(5, "wide pad", "the carry pad", vmode="carry", porta=40, cut=78, res=18, lowcut=28,
                 level=100, pan=64, send1=10, send2=58)
acid = song.track(6, "squelch", "the acid answer", params={"oct": 2},
                  vmode="legato", porta=0, cut=58, res=92, level=114, pan=78, send1=36, send2=16)
song.track(FX1, None, "FX I: a dark quarter echo", fx=Slot("delay", 64, 64, 34, mix=54))
song.track(FX2, None, "FX II: the hall", fx=Slot("hall", 96, 66, 44, mix=80))

# ---- the pad: track scale 4, so a clip's sixteenth is a beat; 2 songkit bars = 32 beats = 8 bars --------------------
E_OCT = ("E3", "E4", "E5")
AM, F, C, G = ("A3", "E4", "C5"), ("A3", "F4", "C5"), ("G3", "E4", "C5"), ("G3", "D4", "B4")
C_WIDE = ("C4", "G4", "E5")
HOLD = 8.25                                       # (a quarter beat past the next chord: carried, never re-attacked)
CHORD_AT = (1, 9, 17, 25)                         # (0-based: steps 2 10 18 26, beat 2 of each chord's first bar)
PAD_VEL = 84


def pad_clip(chords, lead: tuple[str, ...] | None = None) -> Clip:
    cells = [(s // 16, s % 16, HOLD, PAD_VEL, ch) for s, ch in zip(CHORD_AT, chords)]
    if lead:                                       # (step 1: the E octaves, 1 1/4 beats, carried by Am)
        cells.insert(0, (0, 0, 1.25, PAD_VEL, lead))
    return notes(cells, 2).pattern(4)


PAD_INTRO = (pad_clip((AM, F, C, G), lead=E_OCT)
             .lock(1, "porta", 100)                # (Am closing in from the octaves: tau 1.25 s, over two bars)
             .lock(9, "porta", 80).lock(17, "porta", 80).lock(25, "porta", 80))   # (tau 0.8 s: each takes a bar)
PAD_VERSE = pad_clip((AM, F, C, G))                # (the knob's 40: tau 200 ms, landed by beat 3)
PAD_BREAK = (pad_clip((AM, F, C_WIDE, G))
             .trick(17, "porta", 8).trick(25, "porta", 8))   # (glide 80 % of a beat: tau 500 ms, still moving on 3)
PAD_RETURN = (pad_clip((AM, F, C, G))
              .lock(1, "porta", 28).lock(9, "porta", 28).lock(17, "porta", 28).lock(25, "porta", 28))  # (tau 98 ms)

# ---- the bass: A1 F1 C2 G1, two bars a chord; beat 2 of every bar left to the clap and the pad -------------------
ROOTS = ("A1", "F1", "C2", "G1")


def oct_up(n: str) -> str:
    return n[:-1] + str(int(n[-1]) + 1)


def bass_line() -> Clip:
    cells = []
    for i, r in enumerate(ROOTS):
        a, b = 2 * i, 2 * i + 1
        cells += [(a, 0, 3.0, 112, r), (a, 12, 0.75, 84, oct_up(r)), (a, 14, 0.75, 92, r),
                  (b, 0, 3.0, 110, r), (b, 10, 2.0, 100, r), (b, 14, 0.75, 80, oct_up(r))]
    return notes(cells, 8)


BASS = bass_line()
BASS_LONG = notes([(2 * i, 0, 28.0, 86, r) for i, r in enumerate(ROOTS)], 8)   # (the break: one long root a chord)

# ---- the acid: in the gaps after the pad has landed (beats 3-4 of a chord's first bar, the second bar's first half),
# silent on each chord's beats 1 and 2. A slide: a 1 1/4 step and the next with the glide trick at 30 % (value 3);
# a rest before a note: a fresh attack
PHRASE = {   # each chord: (bar, step, note, len, vel, glide) with bar 0 the chord's first bar
    "Am": [(0, 8, "A2", .75, 112, 0), (0, 10, "C3", 1.25, 96, 0), (0, 11, "E3", .75, 104, 3), (0, 13, "D3", .5, 88, 0),
           (0, 14, "C3", 1.25, 100, 0), (0, 15, "A2", .75, 92, 3),
           (1, 2, "E3", .75, 116, 0), (1, 4, "D3", 1.25, 96, 0), (1, 5, "C3", .75, 92, 3), (1, 7, "A2", .5, 86, 0)],
    "F": [(0, 8, "A2", .75, 110, 0), (0, 10, "C3", 1.25, 96, 0), (0, 11, "E3", .75, 106, 3), (0, 13, "C3", .5, 86, 0),
          (0, 14, "A2", .75, 96, 0),
          (1, 2, "C3", .75, 112, 0), (1, 4, "E3", 1.25, 100, 0), (1, 5, "D3", .75, 92, 3), (1, 7, "C3", .5, 84, 0)],
    "C": [(0, 8, "C3", .75, 112, 0), (0, 10, "E3", 1.25, 100, 0), (0, 11, "D3", .75, 94, 3), (0, 13, "C3", .5, 86, 0),
          (0, 14, "B2", 1.25, 96, 0), (0, 15, "C3", .75, 92, 3),
          (1, 2, "E3", .75, 116, 0), (1, 4, "D3", 1.25, 96, 0), (1, 5, "C3", .75, 92, 3), (1, 7, "B2", .5, 86, 0)],
    "G": [(0, 8, "B2", .75, 110, 0), (0, 10, "D3", 1.25, 98, 0), (0, 11, "E3", .75, 104, 3), (0, 13, "D3", .5, 88, 0),
          (0, 14, "B2", 1.25, 96, 0), (0, 15, "A2", .75, 90, 3),
          (1, 2, "D3", .75, 114, 0), (1, 4, "B2", 1.25, 96, 0), (1, 5, "A2", .75, 90, 3), (1, 7, "B2", .5, 84, 0)],
}


def acid_line() -> Clip:
    cells, glides = [], []
    for i, ch in enumerate(("Am", "F", "C", "G")):
        for b, s, n, ln, v, gl in PHRASE[ch]:
            cells.append((2 * i + b, s, ln, v, n))
            if gl:
                glides.append(((2 * i + b) * 16 + s, gl))
    c = notes(cells, 8)
    for st, gl in glides:
        c = c.trick(st, "porta", gl)
    return c


ACID = acid_line()

# ---- the kit (Linen: 1 kick, 3 hat, 4 open hat, 5 clap, 8 rim) ----------------------------------------------------
VERSE_K = drums(8, s1="x.......x......." * 3 + "x.......x.....g.",
                s5="....x.......x...",
                s3="5.3.5.3.5.3.5.3.",
                s8="." * 16 * 7 + "..........g..g.g")
RETURN_K = VERSE_K + drums(8, s4="..............o.", s8="......g.......g.")

# ---- the paragraphs -----------------------------------------------------------------------------------------------
intro = song.part("intro", 8, {pad: PAD_INTRO},
                  about="the pad alone: E octaves close in to Am, then each change drifts over about a bar")
verse = song.part("verse", 8, {kit: VERSE_K, bass: BASS, pad: PAD_VERSE},
                  about="the dry kit and the roots: the suspension on 1, the slide on the clap, landed by the kick on 3")
brk = song.part("break", 8, {bass: BASS_LONG, pad: PAD_BREAK, acid: ACID},
                about="the kit out, one long root a chord, the acid answering; bar 21 opens into a wide C, bar 23 falls "
                      "a fourth in parallel into G")
ret = song.part("return", 8, {kit: RETURN_K, bass: BASS, pad: PAD_RETURN, acid: ACID},
                about="all in, the landing tighter (portamento 28); the loop folds the last G into the E octaves")

song.order(intro, verse, brk, ret)

# ---- the host's check of the one attack -----------------------------------------------------------------------------
# The song's premise (record 74 section 9): the pad is struck once, in bar 1, and every change after it carries. Read
# every sixteenth of bars 1-36 (the loop's first four bars included), 30 ms after the sequencer reaches it: the pad
# alone (the other tracks' notes, hits, tricks and locks taken out) holds 3 voices and sounds 3 at each read, since a
# re-attacked chord would leave its old voices releasing (4 or more); in the whole song the pad holds 3 at each, through
# the three scene switches and the loop.
CHECK_BARS = 36


def one_attack_check() -> None:
    n = 16 * CHECK_BARS
    reads: list[str] = []
    for i in range(n):
        reads += ([] if i == 0 else ["bars 0.0625"]) + ["wait 30", "expect held5 >-1", "expect voices >-1"]
    alone = song.host_reads(reads, 5, "pad_alone")
    whole = song.host_reads(reads, None, "pad_in_song")
    bad = [f"the pad alone, read {i} (bar {i // 16 + 1}, sixteenth {i % 16 + 1}): {alone[2 * i]} held, "
           f"{alone[2 * i + 1]} sounding" for i in range(n) if alone[2 * i] != 3 or alone[2 * i + 1] != 3]
    bad += [f"the whole song, read {i} (bar {i // 16 + 1}, sixteenth {i % 16 + 1}): the pad holds {whole[2 * i]}"
            for i in range(n) if whole[2 * i] != 3]
    if bad:
        more = f"\n  ... {len(bad)} in all" if len(bad) > 20 else ""
        sys.exit("one-attack check:\n  " + "\n  ".join(bad[:20]) + more)
    print(f"  T5: 3 held and 3 sounding alone, 3 held in the whole song, at all {n} sixteenths of bars 1-{CHECK_BARS}")


if __name__ == "__main__":
    song.main()
    if "--check" in sys.argv:
        one_attack_check()
