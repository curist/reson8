# SPDX-License-Identifier: MPL-2.0
"""Terrace. The piano and the horn trade the tune. Keep the guitar opposite the Rhodes."""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Master, Pump, Slot, Song, drums

MIX = Master(eq=(83, 56, 48), comp=36, pump=Pump(40, "kick", 48, False), level=127)


def terrace(song: Song):
    nylon = kit_knobs("Nylon")
    nylon.update({"d1.k1": 32, "d1.k2": 73, "d1.k3": 34, "d1.k4": 50, "d1.k5": 2, "d1.k6": 2,
                  "d1.k7": 40, "d5.k1": 50, "d5.k2": 21})
    kit = song.track(1, None, "Nylon with a low kick", level=110, params={"d5.send2": 22}, **nylon)
    bass = song.track(2, "e-bass", "offbeat bass", params={"oct": 2}, e1=50, e2=1, e3=27, cut=54,
                      a=14, r=46, level=114, pan=64, send1=0, send2=0)
    keys = song.track(3, "e-piano", "Rhodes", e1=39, e3=38, cut=73, r=75, level=107, pan=48,
                      send1=9, send2=30, insert2=Slot("juno", 0, 60, mix=31))
    piano = song.track(4, "grand", "piano", e2=51, r=82, level=126, pan=69, send1=21, send2=43)
    horn = song.track(5, "trumpet", "muted horn", e2=32, cut=59, r=75, level=118, pan=60,
                      send1=29, send2=56)
    guitar = song.track(6, "steel", "picked replies", e2=42, r=72, level=122, pan=83, send1=30, send2=32)
    pad = song.track(7, "moon", "inner voices", params={"oct": 2}, a=54, r=78, cut=53, lowcut=26,
                     level=101, pan=64, send1=0, send2=53)
    song.track(FX1, None, "dotted eighth", fx=Slot("delay", 110, 51, 42, mix=92, extras=(64, None, 14, 29)))
    song.track(FX2, None, "short plate", fx=Slot("plate", 76, 78, 48, mix=96))
    return kit, bass, keys, piano, horn, guitar, pad


def floor(**parts: str):
    return drums(2, s1="x...x...x...x...", **parts).pattern(1, 50, 12)
