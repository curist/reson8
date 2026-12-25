# SPDX-License-Identifier: MPL-2.0
"""Inlet. Start from Dusty for Velvet's kick and hats. Replace the conga on key 8 with Linen's rim.
The rim and the marimba trade places on the backbeat. Only the rim goes to the plate from the kit.
"""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Master, Pump, Slot, Song, drums

MIX = Master(eq=(84, 56, 52), comp=34, pump=Pump(32, "kick", 47, False), level=127)
FOUR = "x...x...x...x..."


def inlet(song: Song):
    rim = {k: v for k, v in kit_knobs("Linen").items() if k.startswith("d8.")}
    kit = song.track(1, None, "Velvet with a wood rim", level=116, params={"d8.send2": 17},
                     **{"d1.k1": 28, "d1.k2": 78, "d1.k4": 50}, **rim)
    bass = song.track(2, "e-bass", "round sub", params={"oct": 2}, e1=23, e2=1, e3=12, a=16, r=56,
                      cut=54, level=117, pan=64, send1=0, send2=0)
    keys = song.track(3, "ep200", "Wurlitzer", e2=46, r=78, level=102, pan=50, send1=11, send2=34,
                      insert2=Slot("juno", 0, 68, mix=38))
    piano = song.track(4, "grand", "felt piano", e2=51, r=84, level=127, pan=76, send1=44, send2=62)
    pad = song.track(5, "sun", "carried chords", vmode="carry", porta=25, cut=49, lowcut=34, r=79,
                     level=98, pan=64, send1=0, send2=61)
    guitar = song.track(6, "nylon", "fingerpicking", e2=55, r=78, level=116, pan=46, send1=32, send2=46)
    hum = song.track(7, "soft square", "hummed line", vmode="mono", porta=28, a=48, r=78, cut=61,
                     level=103, pan=66, send1=35, send2=57, insert2=Slot("chorus", 26, 37, 8, mix=34, extras=(105,)))
    wood = song.track(8, "marimba", "tuned percussion", e2=21, e3=44, r=62, level=119, pan=84,
                      send1=42, send2=36)
    song.track(FX1, None, "dotted eighth", fx=Slot("delay", 110, 61, 45, mix=112, extras=(64, None, 17, 32)))
    song.track(FX2, None, "wide plate", fx=Slot("lush", 82, 91, 58, mix=109, extras=(None, 56)))
    return kit, bass, keys, piano, pad, guitar, hum, wood


def pulse(**sounds: str):
    """Two bars, with a slight swing on the sixteenths. Keep all four kicks on the grid."""
    return drums(2, s1=FOUR, **sounds).pattern(1, 50, 16)
