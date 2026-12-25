# SPDX-License-Identifier: MPL-2.0
"""Relay. Eight chairs, from the bass pair at the centre to the high answer on the right.
Every score is written at sounding pitch. A common dotted echo and hall tie the five rooms together.
"""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Slot, Song


def relay(song: Song, *, middle, low="pure", keys="ep200", voices="ooh choir",
          pick="harp", lead="trumpet", bow="cello", levels, space=68):
    kit = song.track(1, None, "Denim, dry kick and a short splash on the backbeat", level=levels[0],
                     params={"d2.send2": 18, "d3.volume": 74, "d4.volume": 80, "d9.volume": 62},
                     **kit_knobs("Denim"))
    bass = song.track(2, low, "foundation", oct=2, vmode="mono", r=34, level=levels[1], pan=64, send1=0, send2=0)
    mid = song.track(3, middle, "inner line", oct=2, level=levels[2], pan=60, send1=9, send2=12)
    piano = song.track(4, keys, "keys", oct=2, level=levels[3], pan=42, send1=16, send2=space // 2,
                       insert2=Slot("juno", 0, 68, mix=27))
    choir = song.track(5, voices, "upper harmony", oct=2, level=levels[4], pan=70, send1=8, send2=space)
    pluck = song.track(6, pick, "picked figure", oct=2, level=levels[5], pan=88, send1=45, send2=space // 2)
    horn = song.track(7, lead, "call", oct=2, level=levels[6], pan=55, send1=28, send2=space // 2)
    strings = song.track(8, bow, "answer", oct=2, level=levels[7], pan=80, send1=20, send2=space)
    song.track(FX1, None, "dotted eighth", fx=Slot("delay", 110, 52, 48, mix=94, extras=(64, None, 16, 28)))
    song.track(FX2, None, "hall", fx=Slot("lush", space, 90, 52, mix=104, extras=(None, 54)))
    return kit, bass, mid, piano, choir, pluck, horn, strings
