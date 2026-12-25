# SPDX-License-Identifier: MPL-2.0
"""Prism. Burlap on the first track, the bass and low answer in the middle, two sections spread
left and right, a picked pulse, a soloist and a high reply. Each chart gives the chairs different colours.
"""
from songkit import FX1, FX2, Slot, Song


def prism(song: Song, sounds, levels, *, settings, echo: Slot, room: Slot):
    """Start from the strings band's Burlap. Keep the score at sounding pitch on all seven instruments."""
    seats = (
        ("percussion", 64, 0, 0),
        ("bass", 64, 0, 7),
        ("low answer", 45, 11, 32),
        ("left section", 30, 18, 45),
        ("right section", 94, 15, 58),
        ("picked pulse", 76, 43, 37),
        ("solo", 57, 28, 48),
        ("high answer", 85, 27, 60),
    )
    tracks = []
    for n, (seat, preset, level) in enumerate(zip(seats, (None, *sounds), levels, strict=True), 1):
        role, pan, delay, reverb = seat
        knobs = dict(level=level, pan=pan, send1=delay, send2=reverb)
        if preset:
            knobs["oct"] = 2
        tracks.append(song.track(n, preset, role, **{**knobs, **settings.get(n, {})}))
    song.track(FX1, None, "echo", fx=echo)
    song.track(FX2, None, "room", fx=room)
    return tracks


def orchestra(song):
    return prism(song, ("bass", "cello", "grand", "brass stack", "harp", "trumpet", "violin"),
                 (105, 121, 109, 113, 108, 126, 122, 115),
                 settings={1: dict(params={"d6.send2": 49, "d7.send2": 48, "d2.send2": 28}),
                           2: dict(vmode="mono", r=58), 3: dict(a=10, r=65),
                           5: dict(a=5, r=52), 7: dict(send1=10), 8: dict(a=14, r=73)},
                 echo=Slot("delay", 110, 39, 55, mix=75), room=Slot("lush", 79, 88, 52, mix=102, extras=(None, 46)))


def pedals(song):
    return prism(song, ("e-bass", "steel", "supersaw", "bloom", "nylon", "alto", "ink fuzz"),
                 (109, 110, 114, 95, 100, 115, 113, 127),
                 settings={1: dict(params={"d2.send2": 46, "d4.send2": 24}),
                           2: dict(vmode="mono", cut=63, r=68),
                           3: dict(pan=22, r=96, send2=68, insert2=Slot("rat", 68, 58, 80, mix=94)),
                           4: dict(e3="5", e2=90, a=58, r=106, cut=69, lowcut=34, send2=74,
                                   insert2=Slot("juno", 0, 70, mix=54)),
                           5: dict(a=62, r=105, send2=86), 6: dict(pan=102, r=81, send1=67),
                           7: dict(porta=19, r=94, send2=77), 8: dict(r=93, send1=48, send2=79,
                               insert1=Slot("drive", 42, 62, mix=68), insert2=Slot("univibe", 29, 69, 37, mix=46))},
                 echo=Slot("delay", 110, 76, 48, mix=108, extras=(64, None, 28, 56)),
                 room=Slot("lush", 111, 95, 54, mix=119, extras=(None, 61)))


def circuitry(song):
    return prism(song, ("pure", "lava shred", "urchin keys", "vox stab", "marimba", "ink glitch", "pip pwm"),
                 (101, 118, 112, 109, 119, 115, 124, 118),
                 settings={1: dict(params={"d3.volume": 67, "d5.volume": 85, "d8.send1": 32, "d2.send2": 14}),
                           2: dict(vmode="mono", r=32, send2=0), 3: dict(r=24),
                           4: dict(r=48), 5: dict(r=35), 6: dict(r=39), 7: dict(r=33), 8: dict(r=24)},
                 echo=Slot("delay", 78, 58, 47, mix=95), room=Slot("plate", 55, 76, 48, mix=88))
