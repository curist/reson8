#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Slackwater: the chord moves song (record 73), A minor at 84 BPM — carry's bend as the hook.

A tide in two parts: a pad that drifts, lands, sags and falls, and an offbeat stab riff that bends. The bend: a stab on
the "and" of four is stretched over the bar line, and the next bar's chord takes its voices on the downbeat instead of
striking: shared notes stay, the others slide (the glide trick at 50 % of a sixteenth, tau ~89 ms). The kick has the
one; the chord arrives on it with no attack.

  T1  Velvet kit     kick on 1 and 3, clap on 2 and 4, soft eighth hats; conga and shaker in the chorus and return
                     (the record's T8 percussion, played by the kit's own sounds)
  T2  pulse bass     mono, porta 0: roots on the one and the "and" of three; bar 24 holds a low E
  T3  pulse stab     carry, sustaining (S 112, short release: the step length makes the stab), porta 0, between D4
                     and E5: the riff on the and of every beat, the bends
  T5  aurora (h1)    carry, scale 16 (a step a bar), porta 54; a slow filter LFO that a carry never restarts
  T6  squelch        mono legato, porta 0: sixteenths in the riff's gaps, slides by the glide trick
  FX I a dark dotted-eighth delay; FX II the plate

  intro 1-8    the pad alone, carried, drifting (a lock of 127: tau 2 s, it never settles); the shaker from bar 5;
               bar 8's pickup is the first bend
  verse 9-16   kit, bass, riff; the pad lands by beat 3 (porta 54); bends into 12, 13, 16 and 17
  chorus 17-24 the stabs bend into every bar, F G Am rising a tone each, then falling a fourth into Em; the pad
               strikes each bar; bar 24 is the slack water: the kit stops, the bass holds E, the pad sags from Am
               toward Em (glide trick 80 % of a bar) and the return pulls it back before it arrives
  return 25-28 the bends into every bar, the pad bending with them (a lock of 27: tau 91 ms); the last bend lands
               on the outro's first Am
  outro 29-32  the pad drifting again on i - VI - iv - i; bar 32 falls an octave and releases at the end

Writes slackwater.xy; --check renders it with each paragraph's peaks, then plays the carries on the host
and checks each one (a carried change holds the track's voices at its chord's size: no attack under it, so no
release tail; a struck one holds the old chord's voices in release too).
Run from anywhere: python3 tools/demos/slackwater.py [--check]"""
import sys

from songkit import (FX1, FX2, Clip, Master, Slot, Song, drums, midi, name, notes, voicings)

BPM = 84
song = Song("slackwater", "Slackwater: carry's bend as the hook, A minor", BPM, project="slackwater", band="dusty",
            about=["The chord moves song (record 73): a stab riff whose chords bend into the downbeat with carry, and a",
                   "carried pad that drifts, lands, sags and falls. Am F Dm Em; the chorus F G Am Em."],
            master=Master(eq=(66, 62, 62), comp=30))
kit = song.track(1, level=112)
bass = song.track(2, "pulse bass", "mono, roots", params={"oct": 2}, vmode="mono", porta=0, r=30, cut=70,
                  level=110, pan=64, send1=0, send2=4)
# a carried voice keeps the pickup's envelope: the amp sustains (the step length is the stab) and the filter's
# envelope keeps some of its opening, so a bend is still bright at the downbeat it slides into
stab = song.track(3, "pulse stab", "the riff and the bends: carry", vmode="carry", porta=0, s=112, r=26, fs=56,
                  cut=82, level=92, pan=48, send1=26, send2=30)
pad = song.track(5, "aurora", "the tide: carry, a step a bar", vmode="carry", porta=54, r=100, level=116, pan=72, send1=0,
                 send2=56)
acid = song.track(6, "squelch", "the acid: legato, slides by the glide trick", params={"oct": 2}, porta=0,
                  cut=58, level=104, pan=58, send1=22, send2=10)
song.track(FX1, None, "FX I: the dotted-eighth delay", fx=Slot("delay", 110, 58, 46, mix=84))
song.track(FX2, None, "FX II: the plate", fx=Slot("plate", 92, 70, 40, mix=84))

# ---- the harmony ----------------------------------------------------------------------------------------------------
MAIN = ["Am", "F", "Dm", "Em"] * 2                                  # intro, verse; the return is its first four
CHORUS = ["F", "G", "Am", "Em", "F", "G", "Am", "Em"]              # (bar 24's Em is the slack's target)
OUTRO = ["Am", "F", "Dm", "Am"]
ROOT_OF = {"Am": "A1", "F": "F1", "Dm": "D2", "Em": "E2", "G": "G1"}

# ---- T3: the riff and the bends ---------------------------------------------------------------------------------
# A bend's downbeat in slot order (record 73's table): shared notes first, then a rising chord's other notes top-down
# and a falling one's bottom-up, so each new note's nearest held voice is the one it is meant to take
BEND = {("Em", "Am"): "E4 C5 A4", ("Dm", "Em"): "B4 G4 E4", ("Em", "F"): "C5 A4 F4", ("F", "G"): "D5 B4 G4",
        ("G", "Am"): "E5 C5 A4", ("Am", "Em"): "E4 G4 B4", ("Am", "F"): "A4 C5 F4", ("F", "Dm"): "F4 A4 D5"}
BEND_R = {("Dm", "Em"): "E5 B4 G4"}                                # (the return's Dm sits higher: F4 A4 D5)
STRUCK = {"Am": "E4 A4 C5", "F": "F4 A4 C5", "Dm": "D4 F4 A4", "Em": "E4 G4 B4", "G": "G4 B4 D5"}
GLIDE = 5                                                           # the bend's pace: the glide trick at 50 %
PICKUP = 2.25                                                       # held past the next downbeat: it carries
VEL = {2: 86, 6: 74, 10: 82, 14: 78}
PICK_VEL = 100                                                      # the bend's level is the pickup's


def ch(s: str) -> tuple[str, ...]:
    return tuple(s.split())


def riff(bars: list[tuple[str | None, str | None, bool]], n: int | None = None) -> Clip:
    """each bar (voicing it is entered with by a bend or None, the struck voicing, a pickup at its end): a bend's
    downbeat rings 6 steps to the "and" of two (the bar leaves out the "and" of one); the riff stabs the "and" of each
    beat half a step; a pickup is the "and" of four stretched over the bar line. A bar with no struck voicing plays
    only its pickup"""
    cells = []
    porta: list[int] = []
    for b, (entry, struck, pick) in enumerate(bars):
        if entry:
            cells.append((b, 0, 6, 90, ch(entry)))
            porta.append(b * 16)
        for s in ((6, 10) if entry else (2, 6, 10)) if struck else ():
            cells.append((b, s, 0.5, VEL[s], ch(struck)))
        if pick:
            cells.append((b, 14, PICKUP, PICK_VEL, ch(pick if isinstance(pick, str) else struck)))
        elif struck:
            cells.append((b, 14, 0.5, VEL[14], ch(struck)))
    c = notes(cells, n or len(bars))
    for st in porta:
        c = c.trick(st, "porta", GLIDE)
    return c


def entered(chords: list[str], prev: str | None, bends: set[int], table=BEND) -> list[str | None]:
    out, before = [], prev
    for i, c in enumerate(chords):
        out.append((table.get((before, c)) or BEND[before, c]) if i in bends else None)
        before = c
    return out


def voiced(e: str | None, c: str) -> str:
    """the bar's struck voicing: the notes it was entered with, low to high, else the chord's own"""
    return " ".join(sorted(e.split(), key=midi)) if e else STRUCK[c]


# intro: bar 8's Em pickup, struck (nothing to carry), is the first bend
STAB_INTRO = riff([(None, None, False)] * 7 + [(None, None, STRUCK["Em"])])
v_in = entered(MAIN, "Em", {0, 3, 4, 7})
STAB_VERSE = riff([(e, voiced(e, c), i in (2, 3, 6, 7)) for i, (e, c) in enumerate(zip(v_in, MAIN))])
c_in = entered(CHORUS, "Em", set(range(7)))
STAB_CHORUS = riff([(e, voiced(e, c), i < 6) for i, (e, c) in enumerate(zip(c_in[:7], CHORUS[:7]))]
                   + [(None, None, STRUCK["Em"])])                  # bar 24: silent to the pickup
r_in = entered(MAIN[:4], "Em", {0, 1, 2, 3}, BEND_R)
STAB_RETURN = riff([(e, voiced(e, c), True) for e, c in zip(r_in, MAIN[:4])])
# the return's last pickup (Em, G4 B4 E5) carries into the outro's first bar: Am, E5 stays, B4 and G4 up
STAB_OUTRO = notes([(0, 0, 12, 90, ch("E5 C5 A4"))], 4).trick(0, "porta", GLIDE)

# ---- T5: the pad, a step a bar (scale 16: a 16-step pattern lasts 16 bars; the scene switch cuts it) ------------
PAD = {"Am": "E4 C4 A3", "F": "A3 C4 F4", "Dm": "A3 F4 D4", "Em": "G3 B3 E4", "G": "G3 B3 D4",
       "Am_low": "A2 C3 E3"}                                        # slots: shared notes first (record 73)
CARRY, STRIKE = 1.25, 1.0                                           # a step stretched past the next carries


def pad_clip(chords: list[str], lens: list[float], lock: int | None = None,
             glide: dict[int, int] | None = None) -> Clip:
    c = notes([(0, i, ln, 70, ch(PAD[n])) for i, (n, ln) in enumerate(zip(chords, lens))], 1).pattern(16)
    for i in range(len(chords)):
        if lock is not None:
            c = c.lock(i, "porta", lock)
    for i, g in (glide or {}).items():
        c = c.trick(i, "porta", g)
    return c


PAD_INTRO = pad_clip(MAIN, [CARRY] * 8, lock=127)                  # drifting: tau 2,016 ms, never settles
PAD_VERSE = pad_clip(MAIN, [CARRY] * 7 + [STRIKE])                  # the knob's 54: landed by beat 3; bar 16 a step:
#                                     on carry a step ends by the next one, the scene switch's too (bar 17 strikes)
PAD_CHORUS = pad_clip(CHORUS, [STRIKE] * 6 + [CARRY, CARRY], glide={7: 8})   # struck, then 23 -> 24 the sag (80 %)
PAD_RETURN = pad_clip(MAIN[:4], [CARRY] * 4, lock=27)              # bending with the stabs: tau 91 ms
PAD_OUTRO = pad_clip(["Am", "F", "Dm", "Am_low"], [CARRY] * 3 + [STRIKE], lock=127, glide={3: 8})

# ---- T2: the bass -----------------------------------------------------------------------------------------------


def bassline(chords: list[str], lift: bool = False) -> Clip:
    cells = []
    for b, c in enumerate(chords):
        r = midi(ROOT_OF[c])
        cells += [(b, 0, 5, 112, name(r)), (b, 10, 3, 100, name(r))]
        if lift:
            cells.append((b, 14, 1, 84, name(r + 12)))
    return notes(cells, len(chords))


BASS_VERSE = bassline(MAIN)
BASS_CHORUS = bassline(CHORUS[:7], lift=True).then(notes([(0, 0, 15.5, 104, "E1")], 1))   # bar 24: the held E
BASS_RETURN = bassline(MAIN[:4], lift=True)

# ---- T6: the acid, in the riff's gaps (steps 2 6 10 14 are the stabs') -----------------------------------------
TONES = {"Am": "A2 C3 E3", "F": "A2 C3 E3", "Dm": "A2 C3 D3", "Em": "B2 D3 E3", "G": "B2 D3 E3"}
# (step, tone 0 low 1 mid 2 high, length, velocity, slide): a 1.25 step ties into the next, which slides by the trick
FIG = [(0, 0, .75, 100, 0), (3, 1, 1.25, 90, 0), (4, 2, .75, 106, 1), (7, 0, .5, 86, 0), (8, 1, .75, 110, 0),
       (11, 2, 1.25, 94, 0), (12, 1, .75, 100, 1), (13, 0, .5, 84, 0), (15, 1, .75, 90, 0)]


def acid_line(chords: list[str], slide: int, n: int | None = None) -> Clip:
    cells, slides = [], []
    for b, c in enumerate(chords):
        t = TONES[c].split()
        for s, k, ln, v, sl in FIG:
            cells.append((b, s, ln, v, t[k]))
            if sl:
                slides.append(b * 16 + s)
    out = notes(cells, n or len(chords))
    for st in slides:
        out = out.trick(st, "porta", slide)
    return out


ACID_CHORUS = acid_line(CHORUS[:7], 7, 8)                          # 70 %: loose; bar 24 silent
ACID_RETURN = acid_line(MAIN[:4], 5)                                # 50 %: with the bends

# ---- T1: the kit: 1 kick, 3 closed hat, 5 clap, 8 conga, 9 shaker -------------------------------------------
KICK, CLAP, HAT = "x.......x.......", "....x.......x...", "g.o.g.o.g.o.g.o."
EMPTY = "." * 16


def kit_bars(*bars: dict[str, str]) -> Clip:
    keys = sorted({k for b in bars for k in b})
    return drums(len(bars), **{k: "".join(b.get(k, EMPTY) for b in bars) for k in keys})


GROOVE = {"s1": KICK, "s5": CLAP, "s3": HAT}
PERC = {**GROOVE, "s8": "......o...o..o..", "s9": "g.gg.ggg.gg.g.gg"}
KIT_INTRO = kit_bars(*[{}] * 4, *[{"s9": "g...g.g.g...g.g."}] * 4)
KIT_VERSE = kit_bars(*[GROOVE] * 8)
KIT_CHORUS = kit_bars(*[PERC] * 7, {})                             # bar 24: the kit stops
KIT_RETURN = kit_bars(*[PERC] * 4)

# ---- the paragraphs ---------------------------------------------------------------------------------------------
intro = song.part("intro", 8, {pad: PAD_INTRO, stab: STAB_INTRO, kit: KIT_INTRO},
                  about="the pad alone, carried and drifting; bar 8's pickup is the first bend")
verse = song.part("verse", 8, {kit: KIT_VERSE, bass: BASS_VERSE, stab: STAB_VERSE, pad: PAD_VERSE},
                  about="the riff; bends into 12, 13, 16 and 17; the pad lands by beat 3")
chorus = song.part("chorus", 8, {kit: KIT_CHORUS, bass: BASS_CHORUS, stab: STAB_CHORUS, pad: PAD_CHORUS,
                                 acid: ACID_CHORUS},
                   about="a bend into every bar, F G Am up, the fall into Em; bar 24 the slack water")
ret = song.part("return", 4, {kit: KIT_RETURN, bass: BASS_RETURN, stab: STAB_RETURN, pad: PAD_RETURN,
                              acid: ACID_RETURN},
                about="the pad bending with the stabs into every bar")
outro = song.part("outro", 4, {pad: PAD_OUTRO, stab: STAB_OUTRO},
                  about="the last bend lands; the pad drifts and falls an octave")
song.order(intro, verse, chorus, ret, outro)

# ---- the host's check of the carries ------------------------------------------------------------------------------
# The song played on the host with one track's notes left in (the others' notes, hits, tricks and locks taken out),
# each change read 30 ms after it (`bars N` returns a sixteenth before the N-th bar line sounds: the sequencer runs
# ahead of the audio, so the read waits that sixteenth too; measured on the pad's struck bar 18). A carry holds only
# the new chord's 3 voices: the old chord is held past the change (the pickup to 16.25 steps, the pad's step to 1.25
# bars), so a strike there would hold 6. A struck pad chord leaves the old one in its long release, so the track
# sounds more than 3; had it carried, nothing would release. (The stab's strikes on the "and" of two, after a downbeat
# of exactly 6 steps, are the sequencer's off-first rule inside one pattern, which the carry plan's scenario tests;
# the stab's short release leaves no tail to read here.)
SIXTEENTH = round(60000 / BPM / 4)                                 # ms
STAB_CARRY = [9, 12, 13, 16, *range(17, 24), *range(25, 30)]
PAD_CARRY = [*range(2, 17), *range(24, 33)]
PAD_STRIKE = [*range(17, 24)]                                      # (17: across the scene switch; bar 16 a step)


def probe(track: int, marks: list[int]) -> dict[int, tuple[int, int]]:
    """bar -> (the track's held voices, voices sounding) 30 ms after its downbeat, the track alone"""
    reads, now = [], 0
    for b in marks:
        reads += [f"bars {b - 1 - now}", f"wait {SIXTEENTH + 30}", f"expect held{track} >-1", "expect voices >-1"]
        now = b - 1
    got = song.host_reads(reads, track, f"carry{track}")
    return {b: (got[2 * i], got[2 * i + 1]) for i, b in enumerate(marks)}


def carry_check() -> None:
    bad = []
    for t, carry, strike in ((3, STAB_CARRY, []), (5, PAD_CARRY, PAD_STRIKE)):
        at = probe(t, sorted(carry + strike))
        bad += [f"T{t} bar {b}: {at[b]} (held, sounding): a carry holds the new chord's 3 only"
                for b in carry if at[b][0] != 3]
        bad += [f"T{t} bar {b}: {at[b]} (held, sounding): a strike leaves the old chord releasing"
                for b in strike if at[b][0] != 3 or at[b][1] <= 3]
        print(f"  T{t}: {len(carry)} carries hold 3 voices" + (f"; {len(strike)} strikes sound " if strike else "")
              + " ".join(f"{b}:{at[b][1]}" for b in strike))
    if bad:
        sys.exit("carry check:\n  " + "\n  ".join(bad))


if __name__ == "__main__":
    song.main()
    if "--check" in sys.argv:
        carry_check()
