#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Signal Fire — Highline at 138 BPM in A minor: uplifting trance.

Fmaj9 | Gadd9 | Am9 | Em7, two bars each. A rolling sixteenth pulse bass over a legato sub drone; five detuned saws
through the gate's `chord` pattern; a narrow pulse lead with slow vibrato; a sixteenth pluck that thins to eighths
in the first drop; a wide juno pad; a high PM bell; dotted-eighth echo with wobble and smear into a big lush hall.
The master EQ is warm and the kit's top is low-passed for a softer, deeper sheen.

Song: spark 8 (kick, soft shaker, only the last four bars' open hat; dark filter opening over the gated saws, pluck,
pad and bell), roll 8 (the groove with bass, sub and clap), build 8 (snare roll and filters opening), drop1a 8 and
drop1b 8 (the hook and its answer, the first with eighth-note pluck and the second filtered down into the break),
break 8 (pad, lead and bell alone, dark and deep), lift 8 (snare roll, offbeat bass, kick back halfway, filter dark
until the last bars), drop2a 8 and drop2b 8 (hook, full pluck, full kit, juno pad and sub; drop2b adds the bell),
outro 8 (the groove strips back and darkens) and tail 4 (the last Am rings out). The Highline band setup lives in
this file: this is a single song, not a set. Writes signal_fire.xy; --check renders it with each paragraph's peaks.
Run from anywhere: python3 tools/demos/signal_fire.py [--check]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_kits  # noqa: E402
from songkit import FX1, FX2, Master, Pump, Slot, Song, drums, held, lane, line, mod_pat, notes, voicings  # noqa: E402


def kit_knobs(kit: str) -> dict[str, int]:
    """a factory kit's eleven keys as T1's knob lines (tools/gen_kits.py --xy)"""
    return {w[2]: int(w[3]) for w in (ln.split() for ln in gen_kits.xy(kit).splitlines()) if w[:2] == ["knob", "1"]}


MIX = Master(eq=(84, 58, 76), comp=38, pump=Pump(48, "kick", 52, False), level=78)


def highline(song: Song):
    kit = song.track(1, None, "Denim: deep round kick, silky filtered top", level=116, params={
        "d1.k1": 80, "d1.k2": 46, "d1.k3": 60, "d1.k4": 58, "d1.volume": 90,
        "d2.k3": 78, "d2.k4": 58, "d2.ftype": 1, "d2.cut": 106, "d2.send2": 22, "d2.volume": 96,
        "d3.ftype": 1, "d3.cut": 120, "d3.send2": 8, "d3.volume": 90,
        "d4.ftype": 1, "d4.cut": 120, "d4.send2": 12, "d4.volume": 96,
        "d5.k2": 72, "d5.k4": 48, "d5.send2": 28, "d5.volume": 104,
        "d8.send2": 16, "d8.volume": 80,
        "d9.k1": 114, "d9.send2": 12, "d9.volume": 82,
        "d10.send2": 20,
    }, **kit_knobs("Denim"))
    bass = song.track(2, "pulse bass", "the rolling bass, rounded", params={"oct": 2}, e1=0, cut=54, res=22,
                      fenv=80, a=0, d=52, s=98, r=28, level=110, pan=64, send1=0, send2=0)
    sub = song.track(8, "abyss", "the sub: legato drone under the bass", vmode="legato", porta=4, params={"oct": 2},
                     a=10, d=70, s=120, r=34, fenv=0, cut=44, res=10, level=114, pan=64, send1=0, send2=0)
    chords = song.track(3, "supersaw", "five saws through the gate", e1=0, e2=100, e3="5", e4=112,
                        cut=88, res=12, a=6, r=48, lowcut=26, level=104, pan=64, send1=20, send2=52,
                        insert2=Slot("gate", 2, 45, 114, mix=100, extras=(0, 22, 0)))
    lead = song.track(4, "pulse lead", "the lead, smooth and slow-vibrato", vmode="mono", porta=5, e1=44, cut=110,
                      res=32, a=4, d=68, s=112, r=46, level=112, pan=64, send1=38, send2=54,
                      ltype="wobble", lspeed=42, lamt=34, ldest=64, lx=36)
    arp = song.track(5, "pulse pluck", "the pluck, dark and wide", e1=36, cut=80, res=26, fenv=92, a=0, d=56,
                     s=44, r=44, level=114, pan=40, send1=42, send2=40)
    pad = song.track(6, "wide pad", "the wide juno pad", e1=20, e2=96, e3="3", e4=52, cut=74, a=60, r=56,
                     lowcut=28, level=108, pan=64, send1=0, send2=62, insert2=Slot("juno", 0, 68, mix=26))
    bell = song.track(7, "bell", "the high bell, soft and wet", r=88, cut=112, level=118, pan=72, send1=48, send2=72)
    song.track(FX1, None, "dotted eighth echo, wobble and smear", fx=Slot("delay", 110, 62, 44, mix=108,
                                                                          extras=(64, None, 24, 44)))
    song.track(FX2, None, "the big lush hall", fx=Slot("lush", 98, 96, 50, mix=112, extras=(None, 52)))
    return kit, bass, chords, lead, arp, pad, bell, sub


song = Song("signal_fire", "Signal Fire — Highline in A minor", 138, "signalfire", band="chip", master=MIX,
            about=["Fmaj9 | Gadd9 | Am9 | Em7, two bars each. Rolling pulse bass over a legato sub, gated five-saw",
                   "chords, narrow pulse lead, pluck, juno pad and bell. Warm EQ, dark approaches, big lush hall."])
kit, bass, chords, lead, arp, pad, bell, sub = highline(song)


def bars(*b: str) -> str:
    s = "".join(b)
    assert len(s) == len(b) * 16, (len(s), b)
    return s


# ---- harmony: two bars a chord, held long enough for the gate to chop them ---------------------------------------------
CH = voicings("F3 A3 C4 E4 | G3 B3 D4 A4 | A3 C4 E4 B4 | E3 G3 B3 D4")
PADCH = voicings("F3 C4 A4 | G3 D4 B4 | A3 E4 C5 | E3 B3 G4")
CHORDS = held(CH, every=2, len_=31.0, vel=92)
PAD = held(PADCH, every=2, len_=30.0, vel=70)
TAILPAD = held(voicings("A3 C4 E4 B4"), every=4, len_=60, vel=72)
SUB = held(voicings("F1 | G1 | A1 | E1"), every=2, len_=32.5, vel=96)

# ---- bass: rolling sixteenths that leave the downbeat to the kick ------------------------------------------------------
ROOTS = ["F1", "F1", "G1", "G1", "A1", "A1", "E1", "E1"]


def rolling(lift: bool = False, acc: int = 112, mid: int = 94, light: int = 76):
    """sixteenths from step 1 to 15; the offbeat eighths are loudest; lift jumps the last one an octave"""
    cells = []
    for s in range(1, 16):
        v = acc if s in (2, 6, 10, 14) else mid if s in (4, 12) else light
        iv, ln = 0, 0.72
        if lift and s == 14:
            iv, ln = 12, 1.1
        cells.append((s, iv, ln, v, 0))
    return cells


B_ROLL = line((r, rolling()) for r in ROOTS)
B_RUN = line((r, rolling(lift=(b % 2 == 1))) for b, r in enumerate(ROOTS))
B_LIFT = line((r, [(2, 0, 1.6, 108, 0), (6, 0, 1.6, 108, 0), (10, 0, 1.6, 108, 0), (14, 0, 1.6, 108, 0),
                   (15, 0, 0.7, 86, 0)]) for r in ROOTS)

# ---- arp: sixteenths through the chord tones; eighths and softer in the break ------------------------------------------
ARP_TONES = [("F4", "A4", "C5", "E5", "G5", "E5", "C5", "A4"),
             ("G4", "B4", "D5", "A5", "B5", "A5", "D5", "B4"),
             ("A4", "C5", "E5", "B5", "C6", "B5", "E5", "C5"),
             ("E4", "G4", "B4", "D5", "G5", "D5", "B4", "G4")]
ARP_BASIC = notes([(b, s, 0.8, 94 if s % 4 == 0 else 74, tones[(s + (b % 2) * 4) % len(tones)])
                   for b in range(8) for s in range(16) for tones in [ARP_TONES[b // 2]]], 8)
ARP_HALF = notes([(b, s, 1.6, 92 if s % 4 == 0 else 74, tones[((s // 2) + (b % 2) * 4) % len(tones)])
                  for b in range(8) for s in range(0, 16, 2) for tones in [ARP_TONES[b // 2]]], 8)

# ---- lead: the hook, its answering variation and the slower breakdown tune ---------------------------------------------
HOOK = notes([
    (0, 0, 6, 104, "A4"), (0, 6, 2, 92, "C5"), (0, 8, 5, 108, "E5"), (0, 13, 2, 94, "D5"),
    (1, 0, 4, 102, "C5"), (1, 4, 2, 90, "A4"), (1, 6, 2, 96, "C5"), (1, 8, 6, 106, "G5"), (1, 14, 2, 94, "E5"),
    (2, 0, 5, 102, "B4"), (2, 6, 2, 92, "D5"), (2, 8, 5, 108, "G5"), (2, 13, 2, 96, "A5"),
    (3, 8, 6, 108, "A5"), (3, 0, 4, 102, "B4"), (3, 4, 2, 90, "D5"), (3, 6, 2, 94, "E5"), (3, 14, 2, 96, "G5"),
    (4, 0, 5, 104, "E5"), (4, 6, 2, 95, "A5"), (4, 8, 6, 110, "C6"), (4, 14, 2, 96, "B5"),
    (5, 0, 4, 104, "A5"), (5, 4, 2, 90, "E5"), (5, 6, 2, 96, "A5"), (5, 8, 7, 102, "B5"),
    (6, 0, 5, 102, "B4"), (6, 6, 2, 92, "D5"), (6, 8, 5, 106, "E5"), (6, 13, 2, 94, "G5"),
    (7, 0, 4, 102, "E5"), (7, 4, 2, 90, "D5"), (7, 6, 2, 92, "B4"), (7, 8, 8, 98, "A4"),
], 8)
HOOK_VAR = notes([
    (0, 0, 6, 104, "A4"), (0, 6, 2, 92, "C5"), (0, 8, 5, 108, "E5"), (0, 13, 2, 94, "D5"),
    (1, 0, 4, 102, "C5"), (1, 4, 2, 90, "A4"), (1, 6, 2, 96, "C5"), (1, 8, 6, 106, "G5"), (1, 14, 2, 94, "E5"),
    (2, 0, 5, 102, "B4"), (2, 6, 2, 92, "D5"), (2, 8, 5, 108, "G5"), (2, 12, 2, 96, "A5"), (2, 14, 2, 94, "G5"),
    (3, 0, 4, 102, "B4"), (3, 4, 2, 90, "D5"), (3, 6, 2, 94, "E5"), (3, 8, 5, 108, "A5"),
    (3, 13, 2, 96, "G5"), (3, 14, 2, 94, "E5"),
    (4, 0, 4, 104, "A5"), (4, 4, 2, 92, "E5"), (4, 6, 2, 98, "A5"), (4, 8, 4, 108, "C6"), (4, 12, 4, 104, "B5"),
    (5, 0, 4, 102, "E5"), (5, 4, 2, 92, "A5"), (5, 6, 2, 96, "B5"), (5, 8, 6, 106, "C6"), (5, 14, 2, 96, "A5"),
    (6, 0, 4, 102, "B4"), (6, 4, 2, 92, "E5"), (6, 6, 2, 96, "G5"), (6, 8, 5, 108, "B5"), (6, 13, 2, 94, "G5"),
    (7, 0, 4, 102, "D5"), (7, 4, 2, 92, "E5"), (7, 6, 2, 94, "D5"), (7, 8, 4, 98, "B4"), (7, 12, 4, 92, "A4"),
], 8)
BREAK_MEL = notes([
    (0, 0, 10, 86, "A4"), (0, 12, 3, 78, "C5"),
    (1, 0, 14, 86, "E5"), (1, 14, 2, 78, "D5"),
    (2, 0, 8, 84, "D5"), (2, 10, 5, 78, "B4"),
    (3, 0, 14, 84, "A4"),
    (4, 0, 10, 88, "C5"), (4, 12, 3, 80, "E5"),
    (5, 0, 14, 88, "A5"), (5, 14, 2, 80, "G5"),
    (6, 0, 6, 84, "G5"), (6, 8, 7, 80, "E5"),
    (7, 0, 8, 82, "D5"), (7, 10, 5, 78, "B4"),
], 8)

# ---- bell: sparse high notes on the chord tones, left to the echo ------------------------------------------------
BELL = notes([
    (0, 2, 2, 86, "A5"), (0, 10, 2, 78, "E6"),
    (1, 6, 2, 80, "C6"),
    (2, 2, 2, 86, "B5"), (2, 10, 2, 78, "D6"),
    (3, 6, 2, 80, "B5"),
    (4, 2, 2, 86, "C6"), (4, 10, 2, 78, "A5"),
    (5, 6, 2, 80, "E6"),
    (6, 2, 2, 86, "B5"), (6, 10, 2, 78, "G5"),
    (7, 6, 2, 80, "D6"),
], 8)

# ---- kit: Denim's 909-style keys, four on the floor, offbeat open hat, clap on 2 and 4, sixteenth shaker --------
KICK = "x...x...x...x..."
OPEN = "..6...6...6...6."
CLAP = "....x.......x..."
SHK = "4232423242324232"
CRASH = bars("x...............", *["................"] * 7)
K_INTRO = drums(8, s1=KICK, s4=bars(*["................"] * 4 + ["..5...5...5...5."] * 4),
                s9=bars(*["2.2.2.2.2.2.2.2."] * 4 + ["3232323232323232"] * 4))
K_GROOVE = drums(8, s1=KICK, s4=OPEN, s5=CLAP, s9=SHK)
K_BUILD = drums(8, s1=KICK, s4=OPEN, s5=bars(*[CLAP] * 6 + ["................"] * 2), s9=SHK,
                s2=bars(*["................"] * 6 + ["5.5.5.5.5.5.5.5.", "5678567856785678"]))
K_BUILD = K_BUILD.trick(124, "multiply", 3, sound=2).trick(126, "multiply", 5, sound=2)
K_DROP = drums(8, s1=KICK, s4=OPEN, s5=CLAP, s9=SHK, s10=CRASH)
K_DROP_BUSY = drums(8, s1=KICK, s4=OPEN, s5=CLAP, s9=SHK, s10=CRASH,
                    s2=bars(*["................"] * 6 + ["...4............", "....4...4...5678"]))
K_DROP_FULL = drums(8, s1=KICK, s4=OPEN, s5=CLAP, s9=SHK, s10=CRASH, s3=".4.3.4.3.4.3.4.3", s8=".......2.......2",
                    s2=bars(*["................"] * 6 + ["...4............", "....4...4...5678"]))
K_LIFT = drums(8, s1=bars(*["................"] * 4 + [KICK] * 4), s4=OPEN,
               s5=bars(*["................"] * 4 + [CLAP] * 4), s9=SHK,
               s2=bars("3.3.3.3.3.3.3.3.", "4.4.4.4.4.4.4.4.", "5.5.5.5.5.5.5.5.", "6.6.6.6.6.6.6.6.",
                       "4.4.4.4.4.4.4.4.", "5.5.5.5.5.5.5.5.", "6.6.6.6.6.6.6.6.", "5678567856785678"))
K_LIFT = K_LIFT.trick(124, "multiply", 3, sound=2).trick(126, "multiply", 5, sound=2)

# ---- MOD: dark approaches, filter and level lifts, and a close at the end -------------------------------------------
OPEN = mod_pat(8, 16,
               lane("mst", "dfilt", "smooth", bars={0: 28, 7: 64}),
               lane(chords, "cut", "smooth", bars={0: 46, 7: 88}),
               lane(arp, "cut", "smooth", bars={0: 36, 7: 78}),
               lane(chords, "send2", "smooth", bars={0: 26, 7: 48}),
               lane(pad, "cut", "smooth", bars={0: 40, 7: 74}))
BUILD = mod_pat(8, 16,
                lane("mst", "dfilt", "smooth", bars={0: 56, 5: 64, 7: 64}),
                lane(chords, "cut", "smooth", bars={0: 70, 6: 108, 7: 100}),
                lane(arp, "cut", "smooth", bars={0: 56, 6: 96, 7: 86}),
                lane(chords, "send2", "smooth", bars={0: 44, 7: 66}),
                lane(arp, "send1", "smooth", bars={0: 36, 7: 56}))
DROP1B = mod_pat(8, 16,
                 lane("mst", "dfilt", "smooth", bars={0: 64, 5: 64, 6: 48, 7: 34}),
                 lane("mst", "level", "smooth", bars={0: 78, 5: 78, 6: 72, 7: 64}))
BREAK = mod_pat(8, 16,
                lane("mst", "dfilt", "smooth", bars={0: 34, 3: 34, 7: 46}),
                lane("mst", "level", "smooth", bars={0: 62, 3: 58, 7: 68}),
                lane(pad, "cut", "smooth", bars={0: 48, 7: 70}),
                lane(pad, "level", "smooth", bars={0: 90, 7: 102}),
                lane(lead, "level", "smooth", bars={0: 96, 7: 104}),
                lane(lead, "send2", "smooth", bars={0: 58, 7: 78}),
                lane(bell, "level", "smooth", bars={0: 106, 7: 114}))
LIFT = mod_pat(8, 16,
               lane("mst", "dfilt", "smooth", bars={0: 46, 3: 42, 5: 48, 6: 58, 7: 64}),
               lane("mst", "level", "smooth", bars={0: 68, 4: 72, 6: 78, 7: 82}),
               lane(chords, "cut", "smooth", bars={0: 62, 4: 70, 6: 98, 7: 108}),
               lane(arp, "cut", "smooth", bars={0: 50, 4: 60, 6: 90, 7: 102}),
               lane(pad, "cut", "smooth", bars={0: 54, 7: 88}),
               lane(chords, "send2", "smooth", bars={0: 36, 7: 68}))
DRIVE = mod_pat(16, 16,
                lane("mst", "level", "smooth", bars={0: 86, 7: 92, 8: 92, 15: 96}),
                lane(chords, "cut", "smooth", bars={0: 94, 8: 102, 15: 110}),
                lane(arp, "cut", "smooth", bars={0: 86, 15: 100}),
                lane(arp, "send1", "smooth", bars={0: 42, 15: 56}),
                lane(arp, "level", "smooth", bars={0: 114, 15: 120}),
                lane(lead, "level", "smooth", bars={0: 112, 8: 116, 15: 121}),
                lane(pad, "cut", "smooth", bars={0: 80, 15: 102}),
                lane(pad, "send2", "smooth", bars={0: 50, 15: 64}))
OUTRO = mod_pat(8, 16,
                lane("mst", "dfilt", "smooth", bars={0: 64, 7: 36}),
                lane("mst", "level", "smooth", bars={0: 96, 7: 86}),
                lane(chords, "cut", "smooth", bars={0: 92, 7: 64}),
                lane(chords, "level", "smooth", bars={0: 104, 7: 88}),
                lane(arp, "cut", "smooth", bars={0: 78, 7: 52}),
                lane(arp, "level", "smooth", bars={0: 114, 7: 96}),
                lane(pad, "cut", "smooth", bars={0: 78, 7: 52}))
TAIL = mod_pat(4, 16,
               lane("mst", "dfilt", "smooth", bars={0: 64, 3: 40}),
               lane("mst", "level", "smooth", bars={0: 86, 3: 74}),
               lane(pad, "cut", "smooth", bars={0: 78, 3: 48}),
               lane(pad, "send2", "smooth", bars={0: 62, 3: 94}))

spark = song.part("spark", 8, {kit: K_INTRO, chords: CHORDS, arp: ARP_BASIC, pad: PAD, bell: BELL}, mod=OPEN,
                  about="kick and soft shaker, open hat last; dark gated saws, pluck, pad and bell open")
roll = song.part("roll", 8, {kit: K_GROOVE, bass: B_ROLL, sub: SUB, chords: CHORDS, arp: ARP_BASIC, pad: PAD},
                 about="the groove: rolling bass over the sub, offbeat open hat, clap")
build = song.part("build", 8, {kit: K_BUILD, bass: B_ROLL, sub: SUB, chords: CHORDS, arp: ARP_BASIC}, mod=BUILD,
                  about="a snare roll and the filters opening, no lead yet")
drop1a = song.part("drop1a", 8, {kit: K_DROP, bass: B_RUN, sub: SUB, chords: CHORDS, lead: HOOK, arp: ARP_HALF},
                   about="the drop: the hook over the full groove, pluck in eighths")
drop1b = song.part("drop1b", 8, {kit: K_DROP_BUSY, bass: B_RUN, sub: SUB, chords: CHORDS, lead: HOOK_VAR,
                                 arp: ARP_BASIC}, mod=DROP1B,
                   about="the hook answers with the full pluck and a fill; the filter closes into the break")
brk = song.part("break", 8, {lead: BREAK_MEL, pad: PAD, bell: BELL}, mod=BREAK,
                about="kick, bass, chords and pluck out: pad, lead and bell alone, dark and deep")
lift = song.part("lift", 8, {kit: K_LIFT, bass: B_LIFT, sub: SUB, chords: CHORDS, arp: ARP_BASIC, pad: PAD},
                 mod=LIFT, about="the build: snare roll, offbeat bass, kick back halfway, dark until the last bars")
drop2a = song.part("drop2a", 8, {kit: K_DROP_FULL, bass: B_RUN, sub: SUB, chords: CHORDS, lead: HOOK,
                                 arp: ARP_BASIC, pad: PAD}, mod=DRIVE,
                   about="the hook returns over the fuller kit, juno pad and sub")
drop2b = song.part("drop2b", 8, {kit: K_DROP_FULL, bass: B_RUN, sub: SUB, chords: CHORDS, lead: HOOK_VAR,
                                 arp: ARP_BASIC, pad: PAD, bell: BELL}, mod=DRIVE,
                   about="the answer again, with the pad and the bell on top")
outro = song.part("outro", 8, {kit: K_GROOVE, bass: B_ROLL, sub: SUB, chords: CHORDS, arp: ARP_BASIC, pad: PAD},
                  mod=OUTRO, about="the groove strips back and darkens")
tail = song.part("tail", 4, {pad: TAILPAD}, mod=TAIL, about="the last Am chord rings out in the closing filter")

song.order(spark, roll, build, drop1a, drop1b, brk, lift, drop2a, drop2b, outro, tail)

if __name__ == "__main__":
    song.main()
