#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Paper Lantern and Slow Tide (melodic_pair.md), written in songkit and voiced on today's factory sounds.

The two were written 2026-11-05 on presets and a sample bank the firmware no longer has (make_melodic_pair.py, kept
as their record). Their parts, harmony, form and mix settings are that generator's; what changed is the sounds:
each track takes today's nearest preset (SOUNDS), and the percussion track's CR-78 kit, whose models went with the
GPL crop (adce9cf3; a key on one now plays the kick), is the Twill kit. Writes paper_lantern.xy and
slow_tide.xy; --check renders both with each paragraph's peaks. Run: python3 tools/demos/melodic_pair.py [--check]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_kits  # noqa: E402
from songkit import COND, FX1, FX2, Clip, NoteEvent, Song, at  # noqa: E402

# each harmony: bass root, fifth, third, the keys' rootless four-note voicing, the conductor's chord (root and its
# colour), the pad's quiet dyad
PL = {
    'Dm9': ('D2', 'A2', 'F2', 'F3 A3 C4 E4', 'D4 F4 C5 E5', 'A3 E4'),
    'G13': ('G1', 'D2', 'B1', 'F3 A3 B3 E4', 'G3 B3 E4 F4', 'B3 E4'),
    'Cmaj9': ('C2', 'G2', 'E2', 'E3 G3 B3 D4', 'C4 E4 B4 D5', 'G3 D4'),
    'A7': ('A1', 'E2', 'C#2', 'E3 G3 A3 C#4', 'A3 C#4 E4 G4', 'G3 C#4'),
    'Fmaj9': ('F1', 'C2', 'A1', 'E3 G3 A3 C4', 'F3 A3 E4 G4', 'A3 E4'),
    'Em7': ('E2', 'B2', 'G2', 'D3 G3 B3 E4', 'E4 G4 B4 D5', 'G3 D4'),
    'Am9': ('A1', 'E2', 'C2', 'E3 G3 B3 C4', 'A3 C4 G4 B4', 'G3 C4'),
    'C6': ('C2', 'G2', 'E2', 'E3 G3 A3 D4', 'C4 E4 G4 A4', 'G3 A3'),
    'Bbmaj9': ('Bb1', 'F2', 'D2', 'D3 F3 A3 C4', 'Bb3 D4 A4 C5', 'A3 D4'),
    'Fmaj7': ('F1', 'C2', 'A1', 'E3 A3 C4 F4', 'F3 A3 C4 E4', 'A3 E4'),
    'Gsus': ('G1', 'D2', 'C2', 'F3 A3 C4 D4', 'G3 C4 D4 F4', 'C4 F4'),
}
ST = {
    'Cm9': ('C2', 'G2', 'Eb2', 'Eb3 G3 Bb3 D4', 'C4 Eb4 Bb4 D5', 'G3 D4'),
    'Abmaj9': ('Ab1', 'Eb2', 'C2', 'C3 Eb3 G3 Bb3', 'Ab3 C4 G4 Bb4', 'G3 C4'),
    'Ebmaj9': ('Eb2', 'Bb2', 'G2', 'G3 Bb3 D4 F4', 'Eb4 G4 D5 F5', 'Bb3 F4'),
    'Bb13': ('Bb1', 'F2', 'D2', 'Ab3 C4 D4 G4', 'Bb3 D4 G4 Ab4', 'D4 G4'),
    'Fm9': ('F1', 'C2', 'Ab1', 'Ab3 C4 Eb4 G4', 'F3 Ab3 Eb4 G4', 'C4 G4'),
    'G7b9': ('G1', 'D2', 'B1', 'F3 Ab3 B3 D4', 'G3 B3 F4 Ab4', 'B3 F4'),
    'Bb_D': ('D2', 'F2', 'Bb1', 'F3 Bb3 C4 D4', 'Bb3 D4 F4 C5', 'Bb3 F4'),
    'Eb6': ('Eb2', 'Bb2', 'G2', 'G3 Bb3 C4 F4', 'Eb4 G4 Bb4 C5', 'Bb3 C4'),
    'Dbmaj9': ('Db2', 'Ab2', 'F2', 'F3 Ab3 C4 Eb4', 'Db4 F4 C5 Eb5', 'Ab3 Eb4'),
    'Eb_G': ('G1', 'Bb1', 'Eb2', 'G3 Bb3 D4 F4', 'Eb4 G4 D5 F5', 'Bb3 F4'),
    'Bbadd9': ('Bb1', 'F2', 'D2', 'F3 Bb3 C4 D4', 'Bb3 D4 F4 C5', 'Bb3 C4'),
}

# the lead: per part, per bar, (step from 1, length, note); long notes, pickups and rests leave room for answers
PAPER_MELODIES = [
    [[(3, 2, 'A4'), (6, 1, 'C5'), (7, 4, 'E5'), (13, 2, 'D5')],
     [(2, 3, 'B4'), (6, 2, 'A4'), (9, 5, 'G4'), (15, 1, 'E4')],
     [(1, 3, 'G4'), (5, 2, 'B4'), (8, 4, 'D5'), (13, 2, 'E5')],
     [(2, 4, 'E5'), (7, 2, 'C#5'), (11, 3, 'A4'), (15, 1, 'G4')]],
    [[(1, 3, 'F4'), (5, 2, 'A4'), (8, 2, 'C5'), (11, 4, 'E5')],
     [(1, 2, 'D5'), (4, 2, 'B4'), (7, 4, 'A4'), (13, 2, 'G4')],
     [(2, 3, 'E4'), (6, 2, 'G4'), (9, 5, 'D5')],
     [(1, 6, 'C5'), (10, 2, 'B4'), (13, 2, 'G4')]],
    [[(1, 3, 'A4'), (5, 2, 'C5'), (8, 6, 'G5')],
     [(2, 3, 'G5'), (6, 2, 'E5'), (9, 5, 'D5')],
     [(1, 3, 'E5'), (5, 2, 'G5'), (8, 4, 'B5'), (13, 2, 'A5')],
     [(2, 4, 'G5'), (7, 2, 'E5'), (11, 4, 'D5')]],
    [[(1, 3, 'F5'), (5, 2, 'E5'), (8, 4, 'D5'), (13, 2, 'C5')],
     [(2, 3, 'B4'), (6, 2, 'D5'), (9, 4, 'E5'), (14, 1, 'D5')],
     [(1, 5, 'E5'), (8, 3, 'D5'), (12, 2, 'B4')],
     [(1, 10, 'C5')]],
    [[(3, 6, 'D5'), (11, 3, 'C5')], [(2, 7, 'A4'), (12, 3, 'G4')],
     [(3, 5, 'E5'), (10, 4, 'D5')], [(1, 8, 'C5')]],
    [[(3, 5, 'A4'), (10, 4, 'C5')], [(2, 6, 'G4'), (11, 3, 'A4')],
     [(3, 5, 'D5'), (10, 4, 'C5')], [(2, 5, 'B4'), (10, 4, 'D5')]],
]
TIDE_MELODIES = [
    [[(3, 5, 'G4'), (10, 2, 'Bb4'), (13, 3, 'D5')],
     [(2, 6, 'C5'), (11, 3, 'Bb4')],
     [(1, 3, 'G4'), (6, 3, 'Bb4'), (11, 5, 'F5')],
     [(3, 5, 'D5'), (10, 4, 'C5')]],
    [[(2, 4, 'C5'), (8, 3, 'Eb5'), (13, 2, 'G5')],
     [(1, 6, 'Eb5'), (10, 4, 'C5')],
     [(2, 5, 'Bb4'), (9, 4, 'G4')],
     [(3, 4, 'Ab4'), (9, 3, 'G4'), (13, 2, 'B4')]],
    [[(1, 5, 'G5'), (9, 3, 'F5'), (13, 2, 'D5')],
     [(2, 4, 'F5'), (8, 5, 'D5')],
     [(1, 4, 'Eb5'), (7, 3, 'D5'), (12, 4, 'G5')],
     [(2, 6, 'Eb5'), (11, 3, 'C5')]],
    [[(1, 4, 'G5'), (7, 3, 'Eb5'), (12, 3, 'C5')],
     [(2, 5, 'D5'), (10, 4, 'C5')],
     [(1, 5, 'Bb4'), (9, 3, 'G4'), (13, 2, 'F4')],
     [(1, 11, 'Eb4')]],
    [[(3, 8, 'Eb5')], [(2, 5, 'C5'), (10, 4, 'Bb4')],
     [(1, 7, 'G4')], [(4, 6, 'F4')]],
    [[(2, 6, 'Ab4'), (11, 3, 'C5')], [(3, 5, 'B4'), (11, 3, 'D5')],
     [(1, 8, 'Eb5')], [(4, 7, 'D5')]],
]
PROGRESSIONS = {
    False: [['Dm9', 'G13', 'Cmaj9', 'A7'], ['Dm9', 'G13', 'Cmaj9', 'C6'],
            ['Fmaj9', 'Em7', 'Am9', 'G13'], ['Dm9', 'G13', 'Cmaj9', 'Cmaj9'],
            ['Bbmaj9', 'Fmaj7', 'Am9', 'C6'], ['Fmaj9', 'Dm9', 'Gsus', 'G13']],
    True: [['Cm9', 'Abmaj9', 'Ebmaj9', 'Bb13'], ['Fm9', 'Abmaj9', 'Ebmaj9', 'G7b9'],
           ['Ebmaj9', 'Bb_D', 'Cm9', 'Abmaj9'], ['Fm9', 'Bb13', 'Ebmaj9', 'Eb6'],
           ['Dbmaj9', 'Abmaj9', 'Eb_G', 'Bbadd9'], ['Fm9', 'G7b9', 'Cm9', 'G7b9']],
}

# today's nearest preset for each of the 2026-11-05 sounds: (track, then, now)
SOUNDS = {
    False: [(2, "finger_bass knit", "e-bass"), (3, "mellow_ep rayon", "e-piano"), (4, "breath_lead cane", "flute"),
            (5, "saw_pad trio", "wide_pad"), (6, "marimba rayon", "mallet"), (7, "glass_bell rayon", "bell")],
    True: [(2, "round_sub knit", "pulse_bass"), (3, "dusty_keys sample", "dusty_keys"),
           (4, "soft_lead knit", "soft_square"), (5, "glass_pad rayon", "pm_pad"), (6, "koto cane", "nylon"),
           (7, "toy_keys rayon", "glass_keys")],
}


# the quiet parts' faders, set again for today's sounds (the 2026-11-05 ones, pad 48/53, answers 70/66, chimes 54/57,
# percussion 46, left them 20..37 dB under the mix): each part where its role sits under the mix while it sounds, the
# pad 12 dB, the answers 10, the chimes 14, the percussion 16 (a fader's dB is 60 log10(level / 100), 127 at most)
PAD = {False: 75, True: 66}
ANSWERS = {False: 102, True: 107}
CHIMES = {False: 108, True: 127}
PERC = {False: 93, True: 102}


def kit_knobs(name):
    """a kit's keys as knobs (gen_kits.xy's lines), in their order"""
    return {k: int(v) for _, _, k, v in (l.split() for l in gen_kits.xy(name).splitlines())}


def clip(events, hits=None, options=()):
    return Clip(4, tuple(events), hits or {}).pattern(*options)


def drum_clips(slow):
    """T1's six parts and T8's, as the 2026-11-05 generator wrote them"""
    kit, perc = [], []
    for part in range(1, 7):
        rows = {k: [] for k in (1, 2, 3, 4, 5, 8, 9)}
        for bar in range(4):
            cells = {k: ['.'] * 16 for k in rows}
            if slow:
                rhythm = {1: [(0, 'x'), (10, 'o')], 2: [(4, 'o'), (12, 'x')],
                          3: [(0, 'g'), (2, 'o'), (6, 'g'), (8, 'g'), (10, 'o'), (14, 'g')],
                          4: [(15, 'g')], 5: [(11, 'g')], 8: [(7, 'g')], 9: [(3, 'g'), (11, 'g')]}
            else:
                rhythm = {1: [(0, 'x'), (6, 'o'), (10, 'o')], 2: [(4, 'x'), (12, 'x')],
                          3: [(0, 'g'), (2, 'o'), (5, 'g'), (7, 'o'), (10, 'g'), (14, 'o')],
                          4: [(15, 'g')], 5: [(11, 'g')], 8: [(3, 'g'), (9, 'o')],
                          9: [(i, 'g') for i in (1, 3, 7, 9, 11, 15)]}
            if part in (1, 6):
                rhythm = {3: [(2, 'g'), (10, 'g')], 9: [(7, 'g'), (15, 'g')]}
            elif part == 5:
                rhythm = {1: [(0, 'o')], 2: [(12, 'g')], 3: [(2, 'g'), (10, 'g')]}
            if part in (3, 4):
                rhythm[1].append((14, 'g') if bar % 2 else (9, 'g'))
                rhythm[2].append((11, 'g') if bar % 2 else (15, 'g'))
            if part == 4 and bar == 3:
                rhythm[2] += [(10, 'g'), (14, 'o')]
                rhythm[8] += [(13, 'g'), (15, 'o')]
            for k, hits in rhythm.items():
                for pos, v in hits:
                    cells[k][pos] = v
            for k in rows:
                rows[k].append(''.join(cells[k]))
        c = clip((), {k: ''.join(r) for k, r in rows.items()}, (1, 90, 24 if slow else 32))
        if part in (2, 3, 4):                      # a slightly late backbeat and an alternating ghost clap
            c = c.nudge(4, 1).nudge(12, 1).chance(11, "1:2", sound=5)
        kit.append(c)
        prow = {}
        for k, positions in ((5, [6, 14]), (8, [3, 11]), (9, [1, 5, 9, 13])):
            prow[k] = ''.join('g' if part not in (1, 6) and pos in positions and (not slow or (pos + bar) % 3) else '.'
                              for bar in range(4) for pos in range(16))
        perc.append(clip((), prow, (1, 90, 18 if slow else 28)))
    return kit, perc


def parts(slow):
    """the eight four-bar parts of T2..T7 and the conductor (parts 7 and 8 the refrain again, decorated)"""
    harmonies = ST if slow else PL
    melodies = TIDE_MELODIES if slow else PAPER_MELODIES
    progressions = PROGRESSIONS[slow] + PROGRESSIONS[slow][2:4]
    melodies = melodies + [list(melodies[2]), list(melodies[3])]
    out = []
    for part, progression in enumerate(progressions, 1):
        ev = {t: [] for t in (2, 3, 4, 5, 6, 7, COND)}
        for bar, chord in enumerate(progression):
            root, fifth, third, voicing, cond, pad = harmonies[chord]
            o = at(bar) - 1                         # (the parts count steps from 1)
            ev[COND].append(NoteEvent(o + 1, 16, 100, tuple(cond.split())))
            # the bass is written, inversions and the secondary dominant's third too
            bass = [(1, 5, root), (8, 2, fifth), (11, 3, root)] + ([] if slow else [(15, 1, third)])
            if part in (5, 6):
                bass = [(1, 10, root), (13, 2, fifth)]
            ev[2] += [NoteEvent(o + pos, ln, 99 if pos == 1 else 84, (n,)) for pos, ln, n in bass]
            # the keys comp: anticipations, room to breathe, voice leading
            if part in (5, 6):
                comp = [(1, 11, 77)]
            elif slow:
                comp = [(1, 7, 87), (11, 4, 69)] if bar % 2 == 0 else [(2, 8, 82), (13, 2, 65)]
            else:
                comp = [(1, 3.5, 88), (7, 2.5, 73), (12, 3, 79)] if bar % 2 == 0 else [(2, 4, 85), (10, 4, 74)]
            if part in (7, 8):
                comp += [(15, 1, 61)] if bar in (0, 2) else []
            ev[3] += [NoteEvent(o + pos, ln, vel, tuple(voicing.split())) for pos, ln, vel in comp]
            ev[5].append(NoteEvent(o + 1, 13, 70, tuple(pad.split())))   # a dyad: colour, not the full chord again
            ev[4] += [NoteEvent(o + pos, ln, 96 if pos <= 3 else 85, (n,)) for pos, ln, n in melodies[part - 1][bar]]
            if part in (7, 8) and bar in (0, 2):     # the refrain's decoration, clear of the next bar's long note
                ev[4].append(NoteEvent(o + 16, .5, 72, (melodies[part - 1][bar][-1][2],)))
            orn = voicing.split()                   # the answers, most in the last refrain
            if part in (1, 2):
                answers = [(15, 1, orn[-1])] if bar in (1, 3) else []
            elif part in (5, 6):
                answers = [(12, 2, orn[1])]
            else:
                answers = [(6, 1, orn[-1]), (14, 1.5, orn[-2])] + ([(10, 1, orn[0])] if part in (7, 8) else [])
            ev[6] += [NoteEvent(o + pos, ln, 72 if part < 7 else 78, (n,)) for pos, ln, n in answers]
            if bar in (0, 2):
                ev[7].append(NoteEvent(o + 4, 2, 69, (orn[-1][:-1] + str(int(orn[-1][-1]) + 1),)))
        # (the 2026-11-05 generator's pattern grooves: in Slow Tide all six tracks 12, in Paper Lantern the bass, keys
        #  and answers 20, the rest 0)
        out.append({t: clip(e, options=(1, 90, 0 if t == COND else 12 if slow else 20 if t in (2, 3, 6) else 0))
                    for t, e in ev.items()})
    return out


def make(name, slow):
    tempo = 86 if slow else 108
    song = Song(name, f"{name.replace('_', ' ').title()}: {'downtempo' if slow else 'a dreamy broken beat'} "
                f"(melodic_pair.md)", tempo, project=name.title(), band="dusty" if slow else "parlour", groove="swing",
                master={"lo": 63, "hi": 65 if slow else 69, "comp": 40, "level": 101},
                about=["Written 2026-11-05 on sounds since removed; voiced on today's factory presets "
                       "(tools/demos/melodic_pair.py)."])
    now = {t: p for t, _, p in SOUNDS[slow]}
    tr = {1: song.track(1, about=f"the {'Velvet' if slow else 'Linen'} kit",
                        **{"engine": "kit", **kit_knobs('Velvet' if slow else 'Linen'), "level": 82 if slow else 88,
                           "d2.volume": 73, "d3.volume": 62, "d4.volume": 50, "d5.volume": 58, "d8.volume": 57,
                           "d9.volume": 53, "d2.send2": 14, "d8.pan": 44, "d9.pan": 82})}
    knobs = {  # the 2026-11-05 mix: each track's knobs after its preset
        2: dict(brain="no", level=87 if slow else 94, r=26),
        3: dict(brain="no", level=89 if slow else 97, r=55, send1=10, send2=25 if slow else 22),
        4: dict(brain="no", vmode="mono", porta=5, level=91 if slow else 96, a=26 if slow else 22, r=44, send1=25,
                send2=30),
        5: dict(brain="no", level=PAD[slow], a=66, r=58, send2=45),
        6: dict(brain="harmony", level=ANSWERS[slow], r=40, send1=30, send2=25, pan=46),
        7: dict(brain="harmony", level=CHIMES[slow], r=49, send1=35, send2=38, pan=80),
    }
    role = {2: "bass", 3: "keys", 4: "lead", 5: "pad", 6: "answers", 7: "chimes"}
    for t in range(2, 8):
        tr[t] = song.track(t, now[t], role[t], params={"oct": 2}, **knobs[t])
    tr[8] = song.track(8, about="percussion, the Twill kit",
                       **{"engine": "kit", **kit_knobs('Twill'), "level": PERC[slow], "d5.pan": 40, "d8.pan": 86,
                          "d9.pan": 73, "send2": 12})
    # the conductor harmonises the ornaments (T6, T7); the written lead keeps its passing notes
    tr[COND] = song.track(COND, e1=0, e2=3 if slow else 0, e3=0, e4=0)
    song.track(FX1, engine="delay", e1=80, e3=58 if slow else 52, e4=57)
    song.track(FX2, engine="hall", e2=61 if slow else 52)

    kit, perc = drum_clips(slow)
    pp = parts(slow)
    # the scenes: (drum part, part, mutes T1..T9); paired four-bar parts make the eight-bar phrases
    SCENES = [("intro", 1, 1, 'xx.x.x.x.'), ("intro", 1, 2, 'xx.x.x.x.'),
              ("verse", 2, 1, '.....xxx.'), ("verse", 2, 2, '.....xxx.'),
              ("refrain", 3, 3, '.......x.'), ("refrain", 4, 4, '.......x.'),
              ("bridge", 5, 5, '......xx.'), ("bridge", 5, 6, '......xx.'),
              ("final", 3, 7, '.........'), ("final", 4, 8, '.........'),
              ("outro", 6, 3, 'xx.x.xxx.'), ("outro", 6, 4, 'xx.x.xxx.')]
    ps = []
    for i, (what, drum, part, mask) in enumerate(SCENES):
        clips = {tr[1]: kit[drum - 1], tr[8]: perc[drum - 1], **{tr[t]: pp[part - 1][t] for t in (2, 3, 4, 5, 6, 7, COND)}}
        mute = [tr[t] for t, m in zip((1, 2, 3, 4, 5, 6, 7, 8, COND), mask) if m == 'x']
        ps.append(song.part(f"{what} {'ab'[i % 2]}", 4, {t: c for t, c in clips.items() if t not in mute}, mute=mute,
                            about=f"drums {drum}, part {part}"))
    order = ([1, 2, 3, 4, 3, 4, 5, 6, 7, 8, 9, 10, 9, 10, 11, 12] if slow else
             [1, 2, 3, 4, 3, 4, 5, 6, 5, 6, 7, 8, 3, 4, 9, 10, 9, 10, 11, 12])
    song.order(*(ps[i - 1] for i in order))
    return song


DEMO_NAMES = ("paper_lantern", "slow_tide")

if __name__ == "__main__":
    lantern, tide = DEMO_NAMES
    make(lantern, False).main()
    make(tide, True).main()
