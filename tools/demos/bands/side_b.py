# SPDX-License-Identifier: MPL-2.0
"""Side B, the eight tracks shared by Window Seat and Loose Change.

Start from band="dusty" for Velvet. Keep the same seats and sends on both sides,
even where a player sits out. The upright's written pitches are concert pitches.
"""
from songkit import FX1, FX2, Clip, Slot, Song, at, drums


def side_b(song: Song):
    kit = song.track(1, None, "Velvet", level=100, params={"d2.send2": 20, "d8.send2": 24})
    ep = song.track(2, "ep200", "Wurlitzer", r=68, level=104, pan=55, send1=4, send2=28)
    bass = song.track(3, "bass", "upright", params={"oct": 2}, vmode="mono", r=36, level=116, pan=64,
                      send1=0, send2=5)
    guitar = song.track(4, "nylon", "picked melody", r=62, level=120, pan=73, send1=26, send2=36)
    flute = song.track(5, "flute", "answers", vmode="mono", r=46, level=102, pan=52, send1=22, send2=46)
    keys = song.track(6, "dusty keys", "short chords", r=82, level=108, pan=70, send1=6, send2=18)
    wood = song.track(7, "marimba", "offbeats", r=80, level=116, pan=48, send1=24, send2=32)
    piano = song.track(8, "grand", "piano", r=58, level=124, pan=62, send1=12, send2=38)
    song.track(FX1, fx=Slot("delay", 110, 54, 32, mix=56))
    song.track(FX2, fx=Slot("room", 76, 62, 48, mix=74))
    return kit, ep, bass, guitar, flute, keys, wood, piano


def backbeat(swing: int, **parts: str) -> Clip:
    """Two bars. Sit behind the kick on 2 and 4 and pull the last hat forward."""
    beat = drums(2, **parts).pattern(1, 50, swing)
    for bar in range(2):
        beat = beat.nudge(at(bar, 4), 3).nudge(at(bar, 12), 4).nudge(at(bar, 14), -2)
    return beat
