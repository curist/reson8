#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Mirrorball: disco funk, A minor (Dorian in the verses), 120 BPM.

Four on the floor on the Sequin kit (its long boom, the bodied clap, the open hat on every off-beat, a shaker in the
choruses, the conga in the break), an octave bass, a clav chopping sixteenths, strings held under the choruses, a horn
section on the pushes, and the tune on the felt violin — the disco string line, one bow at a time.

  T1  Sequin kit      kick, snare under the clap, closed and open hats (choked), shaker 9, conga 8, toms in fills
  T2  rubber          the bass, mono: octaves on the eighths in the choruses, the Dorian figure in the verses
  T3  clav            the guitar's job: rootless chords chopped on the sixteenths
  T4  wide pad        the strings, held: two notes of the chord
  T5  pm brass        the horns: stabs on the one and the pushes
  T6  e-piano         soft chords on the verse's one and the and of two
  T7  violin          the tune
  T8  comet           h1's TIDE COMET, the sweep down: a whoosh into the choruses and out of the break

Verse Am9 - D9 (i - IV, the Dorian vamp), pre-chorus Fmaj7 - Em7 - Dm7 - E7, chorus Fmaj7 - G6 - Em7 - Am9 then
Dm9 - G13 - Cmaj7 - E7. The kit is Sequin's eleven keys written onto T1 (tools/gen_kits.py --xy: no band has it).
Notes are written where they sound (a preset's octave is not applied to sequenced notes).
Writes mirrorball.xy; --check renders it with each paragraph's peaks. Run from anywhere:
python3 tools/demos/mirrorball.py [--check]"""
import subprocess
import sys

from songkit import ROOT, Clip, Song, drums, midi, name, notes

song = Song("mirrorball", "Mirrorball: disco funk in A minor, four on the floor", 120, project="mirrorball",
            band="keys",                                 # (its kit, Loom, is replaced by Sequin's keys below)
            about=["Sequin's kit, an octave bass, a clav, strings, horns, and the violin singing the tune.",
                   "intro, verse, pre, chorus, verse, pre, chorus, break, chorus twice, outro."])


def kit_knobs(kit: str) -> dict[str, str]:
    """a factory kit's keys as T1's knob lines (tools/gen_kits.py --xy), in order: each model before its knobs"""
    out = subprocess.run([sys.executable, str(ROOT / "tools/gen_kits.py"), "--xy", kit], capture_output=True,
                         text=True, check=True).stdout
    return {w[2]: w[3] for w in (ln.split() for ln in out.splitlines()) if w[:2] == ["knob", "1"]}


kit = song.track(1, None, "Sequin", level=118, **kit_knobs("Sequin"))
bass = song.track(2, "rubber", "the bass", params={"vmode": 1, "r": 40, "oct": 2}, level=118, pan=64, send2=6)
clav = song.track(3, "clav", "the chops", params={"r": 30}, level=88, pan=84, send1=12, send2=22)
strings = song.track(4, "wide pad", "the strings", params={"a": 76, "r": 60}, level=82, pan=40, send1=8, send2=64)
horn = song.track(5, "pm brass", "the horns", params={"r": 44}, level=96, pan=58, send1=10, send2=40)
ep = song.track(6, "e-piano", "the verse's chords", params={"r": 56}, level=86, pan=72, send1=16, send2=38)
lead = song.track(7, "violin", "the tune", params={"vmode": 1}, level=106, pan=64, send1=34, send2=56)
fx = song.track(8, "comet", "the whoosh", params={"r": 90}, level=84, pan=64, send1=40, send2=80)

CH = {                                              # the bass's root, the rootless voicing above it
    "Am9":   ("A1", ("C4", "E4", "G4", "B4")),
    "D9":    ("D2", ("F#3", "A3", "C4", "E4")),
    "Fmaj7": ("F1", ("A3", "C4", "E4", "G4")),
    "Em7":   ("E2", ("G3", "B3", "D4", "F#4")),
    "Dm7":   ("D2", ("F3", "A3", "C4", "E4")),
    "E7":    ("E2", ("G#3", "B3", "D4", "F#4")),
    "G6":    ("G1", ("B3", "D4", "E4", "G4")),
    "Dm9":   ("D2", ("F3", "A3", "C4", "E4")),
    "G13":   ("G1", ("F3", "A3", "B3", "E4")),
    "Cmaj7": ("C2", ("E3", "G3", "B3", "D4")),
}
VAMP = ["Am9", "D9", "Am9", "D9"]
PRE = ["Fmaj7", "Em7", "Dm7", "E7"]
CHA = ["Fmaj7", "G6", "Em7", "Am9"]
CHB = ["Dm9", "G13", "Cmaj7", "E7"]


def written(*bars, n: int | None = None) -> Clip:
    """a line bar by bar, each (step, length, note, velocity)"""
    return notes([(b, s, ln, v, nn) for b, bar in enumerate(bars) for s, ln, nn, v in bar], n)


# ---- the bass -----------------------------------------------------------------------------------------------------
OCTAVES = [(0, 0, 1.5, 118), (2, 12, 1, 100), (4, 0, 1.5, 112), (6, 12, 1, 100), (8, 0, 1.5, 114), (10, 12, 1, 100),
           (12, 0, 1, 110), (13, 0, 0.5, 78), (14, 12, 1, 104), (15, 10, 0.5, 86)]
DORIAN = [(0, 0, 1, 118), (3, 12, 0.5, 96), (4, 10, 0.5, 84), (6, 7, 1, 98), (8, 0, 1, 112), (10, 12, 0.5, 100),
          (11, 0, 0.5, 78), (12, 3, 1, 96), (14, 5, 0.5, 92), (15, 7, 0.5, 98)]


def bassline(chords, fig) -> Clip:
    return notes([(b, s, ln, v, name(midi(CH[c][0]) + iv)) for b, c in enumerate(chords) for s, iv, ln, v in fig],
                 len(chords))


# ---- the clav, the e-piano, the strings, the horns -----------------------------------------------------------------
CHOP = [(0, 104), (3, 76), (6, 96), (8, 88), (10, 76), (11, 92), (14, 98)]


def chops(chords) -> Clip:
    """the chord's top three, a sixteenth long, on the funk's steps"""
    return notes([(b, s, 0.5, v, CH[c][1][1:]) for b, c in enumerate(chords) for s, v in CHOP], len(chords))


def pads(chords, vel: int = 72) -> Clip:
    """the strings: the chord's top two, held the bar"""
    return notes([(b, 0, 15.5, vel, CH[c][1][2:]) for b, c in enumerate(chords)], len(chords))


def comps(chords, vel: int = 76) -> Clip:
    """the e-piano: the chord's lower three on the one, again on the and of two"""
    return notes([(b, s, ln, vel - d, CH[c][1][:3]) for b, c in enumerate(chords)
                  for s, ln, d in ((0, 5.5, 0), (6, 3.5, 12))], len(chords))


def hits(chords, at=((0, 1, 108), (3, 0.5, 86), (14, 1, 98)), vel: int = 0) -> Clip:
    """the horns: the chord's top three on the one, a push, and the and of four"""
    return notes([(b, s, ln, v + vel, CH[c][1][1:]) for b, c in enumerate(chords) for s, ln, v in at], len(chords))


# ---- the tune -----------------------------------------------------------------------------------------------------
V1 = written([(0, 2, "E5", 100), (2, 2, "G5", 104), (4, 4, "A5", 110), (10, 2, "G5", 96), (12, 2, "E5", 98),
              (14, 2, "D5", 94)],
             [(0, 6, "F#5", 104), (6, 2, "E5", 96), (8, 4, "D5", 100), (12, 4, "A4", 94)],
             [(0, 2, "C5", 98), (2, 2, "D5", 100), (4, 4, "E5", 106), (8, 2, "G5", 104), (10, 2, "E5", 98),
              (12, 4, "D5", 98)],
             [(0, 8, "E5", 104), (8, 2, "D5", 96), (10, 2, "C5", 94), (12, 4, "A4", 96)])
V2 = written([(0, 2, "A5", 108), (2, 2, "G5", 100), (4, 2, "E5", 100), (6, 2, "G5", 104), (8, 6, "A5", 110),
              (14, 2, "C6", 108)],
             [(0, 4, "B5", 108), (4, 2, "A5", 100), (6, 2, "F#5", 100), (8, 8, "E5", 104)],
             [(0, 2, "G5", 102), (2, 2, "A5", 104), (4, 2, "C6", 110), (6, 2, "B5", 104), (8, 4, "A5", 106),
              (12, 4, "G5", 100)],
             [(0, 6, "F#5", 104), (6, 2, "E5", 98), (8, 4, "D5", 100), (12, 4, "E5", 102)])
PRE_L = written([(0, 4, "A4", 96), (4, 4, "C5", 100), (8, 4, "E5", 104), (12, 4, "G5", 106)],
                [(0, 4, "G4", 96), (4, 4, "B4", 100), (8, 4, "D5", 104), (12, 4, "F#5", 106)],
                [(0, 4, "F4", 98), (4, 4, "A4", 102), (8, 4, "C5", 106), (12, 4, "E5", 108)],
                [(0, 2, "B4", 104), (2, 2, "D5", 106), (4, 2, "E5", 108), (6, 2, "G#5", 110), (8, 8, "B5", 114)])
CHA_L = written([(0, 3, "C6", 112), (3, 1, "A5", 100), (4, 4, "G5", 104), (8, 2, "A5", 106), (10, 2, "C6", 110),
                 (12, 4, "A5", 104)],
                [(0, 3, "B5", 110), (3, 1, "G5", 100), (4, 4, "E5", 104), (8, 2, "G5", 104), (10, 2, "B5", 108),
                 (12, 4, "A5", 104)],
                [(0, 3, "G5", 108), (3, 1, "E5", 98), (4, 4, "B4", 100), (8, 2, "D5", 102), (10, 2, "E5", 104),
                 (12, 4, "G5", 106)],
                [(0, 12, "A5", 110), (12, 2, "G5", 100), (14, 2, "E5", 98)])
CHB_L = written([(0, 3, "A5", 110), (3, 1, "F5", 98), (4, 4, "E5", 102), (8, 2, "F5", 104), (10, 2, "A5", 108),
                 (12, 4, "C6", 110)],
                [(0, 6, "B5", 110), (6, 2, "A5", 100), (8, 4, "G5", 104), (12, 4, "F5", 100)],
                [(0, 3, "E5", 104), (3, 1, "G5", 100), (4, 4, "B5", 108), (8, 4, "C6", 110), (12, 4, "B5", 106)],
                [(0, 4, "G#5", 108), (4, 4, "B5", 110), (8, 8, "E5", 104)])

WHOOSH = written([], [], [], [(0, 15.5, "A3", 100)])        # the sweep down across a paragraph's last bar
LAST_HIT = notes([(0, 0, 2, 116, CH["Am9"][1][1:])], 1)     # the band's last chord, one stab

# ---- the kit ------------------------------------------------------------------------------------------------------
FLOOR = dict(s1="x...x...x...x...", s5="....x.......x...", s2="....o.......o...", s3="x.g.x.g.x.g.x.g.",
             s4="..x...x...x...x.")
VERSE_K = drums(4, **FLOOR)
CHORUS_K = drums(4, s9="gogogogogogogogo", **FLOOR)
FILL_K = drums(4, **{k: v * 3 + v[:12] + "...." for k, v in FLOOR.items() if k != "s2"},
               s2="....o.......o..." * 3 + "....o.......xxxx", s6="................" * 3 + "........x.x.....",
               s7="................" * 3 + "....x.x.........", s9="gogogogogogogogo" * 4)
INTRO_K = drums(4, s1="x...x...x...x...", s3="x.g.x.g.x.g.x.g.", s4="................" * 2 + "..x...x...x...x." * 2,
                s5="................" * 3 + "....x.......xxxx")
BREAK_K = drums(4, s1="x...x...x...x...", s5="....x.......x...", s8="..x..x....x.x...", s9="g.g.g.g.g.g.g.g.")
BUILD_K = drums(4, s1="x...x...x...x...", s5="....x.......x...", s8="..x..x....x.x...",
                s3="x.x.x.x.x.x.x.x." * 2 + "xxxxxxxxxxxxxxxx" * 2, s2="................" * 3 + "o.o.o.o.xxxxXXXX")
END_K = drums(1, s1="x...............", s5="x...............", s4="x...............")

# ---- the paragraphs -----------------------------------------------------------------------------------------------
intro = song.part("intro", 4, {kit: INTRO_K, fx: WHOOSH}, about="the floor alone, the hats opening, the whoosh")
vamp = song.part("vamp", 4, {kit: VERSE_K, bass: bassline(VAMP, DORIAN), clav: chops(VAMP)},
                 about="Am9 - D9: the bass and the clav find the pocket")
verse1 = song.part("verse", 4, {kit: VERSE_K, bass: bassline(VAMP, DORIAN), clav: chops(VAMP), ep: comps(VAMP),
                                lead: V1}, about="the violin's first line")
verse2 = song.part("verse", 4, {kit: VERSE_K, bass: bassline(VAMP, DORIAN), clav: chops(VAMP), ep: comps(VAMP),
                                lead: V2}, about="its answer, an octave higher")
pre = song.part("pre", 4, {kit: FILL_K, bass: bassline(PRE, OCTAVES), clav: chops(PRE), strings: pads(PRE, 64),
                           lead: PRE_L, fx: WHOOSH}, about="IV - iii - ii - V, the violin climbing to E7")
chA = song.part("chorus", 4, {kit: CHORUS_K, bass: bassline(CHA, OCTAVES), clav: chops(CHA), strings: pads(CHA),
                              horn: hits(CHA), lead: CHA_L}, about="the hook: octaves, strings, horns")
chB = song.part("chorus", 4, {kit: FILL_K, bass: bassline(CHB, OCTAVES), clav: chops(CHB), strings: pads(CHB),
                              horn: hits(CHB), lead: CHB_L}, about="ii - V - I - V of vi, back round")
brk = song.part("break", 4, {kit: BREAK_K, bass: bassline(VAMP, DORIAN)}, about="the bass, the clap, the conga")
build = song.part("build", 4, {kit: BUILD_K, bass: bassline(VAMP, DORIAN), clav: chops(VAMP), ep: comps(VAMP),
                               fx: WHOOSH}, about="the band coming back, the hats doubling, the snare roll")
outro = song.part("outro", 4, {kit: VERSE_K, bass: bassline(VAMP, DORIAN), clav: chops(VAMP), ep: comps(VAMP)},
                  about="the vamp, the strings gone")
end = song.part("end", 1, {kit: END_K, horn: LAST_HIT, bass: notes([(0, 0, 4, 118, "A1")], 1)},
                about="one last hit on Am9")

song.order(intro, vamp, verse1, verse2, pre, chA, chB, verse1, verse2, pre, chA, chB, brk, build, chA, chB, chA, chB,
           outro, end)

if __name__ == "__main__":
    song.main()
