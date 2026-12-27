# SPDX-License-Identifier: MPL-2.0
"""Turnstile. Two drummers share Wire's metal. A pluck takes the third seat for the woven replies."""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Master, Slot, Song

MIX = Master(eq=(76, 60, 65), comp=36, level=125)


def turnstile(song: Song):
    wire = kit_knobs("Wire")
    bells = {k: v for k, v in wire.items() if k.startswith(("d10.", "d11."))}
    hats = {k: v for k, v in wire.items() if k.startswith(("d3.", "d4."))}
    metal = {"d10.send1": 34, "d10.send2": 25, "d11.send2": 32,
             "d10.volume": int(bells["d10.volume"]) - 5, "d11.volume": int(bells["d11.volume"]) - 5}
    back = song.track(1, None, "Burlap break", engine="kit", level=116, pan=64, send1=0, send2=0,
                      params={**metal, "d2.send2": 22, "d2.volume": 72, "d5.volume": 62,
                              "d3.volume": 98, "d4.volume": 88},
                      **{**kit_knobs("Burlap"), **bells})
    low = song.track(2, None, "Velvet kick, toms and conga", engine="kit", level=119, pan=64, send1=0, send2=0,
                     params={**metal, "d4.send2": 19, "d1.k2": 55, "d1.volume": 86,
                             "d6.k4": 9, "d7.k4": 12, "d6.k2": 37, "d7.k2": 29,
                             "d8.k7": 66, "d8.k2": 32, "d8.volume": 66, "d8.send2": 17, "d7.send2": 14},
                     **{**kit_knobs("Velvet"), **hats, **bells})
    pluck = song.track(3, "pm pluck", "woven reply", oct=2, level=113, pan=43, send1=27, send2=25, r=44)
    sub = song.track(4, "pure", "mono sub", oct=2, level=122, pan=64, vmode="mono", r=35, send1=0, send2=0)
    keys = song.track(5, "dusty keys", "short chords", oct=2, level=106, pan=48, r=49, send1=12, send2=32,
                      insert2=Slot("juno", 0, 61, mix=24))
    vox = song.track(6, "soul chop", "vocal calls", oct=2, level=127, pan=68, r=40, send1=43, send2=37)
    stab = song.track(7, "pulse stab", "echo chords", oct=2, level=101, pan=80, r=33, send1=49, send2=21)
    wood = song.track(8, "marimba", "wooden answer", oct=2, level=115, pan=78, r=45, send1=23, send2=24)
    song.track(FX1, fx=Slot("delay", 110, 49, 46, mix=86, extras=(64, None, 16, 28)))
    song.track(FX2, fx=Slot("plate", 68, 82, 48, mix=89))
    return back, low, pluck, sub, keys, vox, stab, wood
