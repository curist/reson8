# SPDX-License-Identifier: MPL-2.0
"""Haze, an ambient house band: Low Orbit's eight tracks.

Sequin's long boom under a dark TIDE drone for the bass, TIDE's SUN for the pad, a grand piano for the figure, INK's
theremin for the tune, KOI's rain, a KNOT bell and TIDE's comet for the sweeps. Long sends: a quarter-note echo and
the hall. Sequin is no band's kit, so its eleven keys are written onto T1 (tools/gen_kits.py --xy).

Sequin's keys: 1 kick, 2 snare, 3 closed hat, 4 open hat, 5 clap, 6 low tom, 7 high tom, 8 conga, 9 shaker,
10 pluck, 11 FM blip.
"""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Slot, Song


def haze(song: Song):
    kit = song.track(1, None, "Sequin", level=92, **kit_knobs("Sequin"))
    bass = song.track(2, "abyss", "the drone bass", r=40, level=108, pan=64, send1=0, send2=20)
    pad = song.track(3, "sun", "the pad", r=70, level=104, pan=64, send1=10, send2=60)
    piano = song.track(4, "grand", "the figure", r=74, level=127, pan=46, send1=36, send2=56)
    lead = song.track(5, "theremin", "the tune", vmode="mono", level=110, pan=70, send1=30, send2=64)
    rain = song.track(6, "koi rain", "the rain", r=70, level=112, pan=30, send1=40, send2=72)
    bell = song.track(7, "pure", "the bell", r=72, level=124, pan=92, send1=50, send2=70)
    comet = song.track(8, "comet", "the sweeps", r=86, level=100, pan=64, send1=0, send2=90)
    song.track(FX1, None, "FX I: a quarter echo, dark", fx=Slot("delay", 64, 52, 48, mix=70))
    song.track(FX2, None, "FX II: the hall", fx=Slot("hall", 108, 66, 44, mix=86))
    return kit, bass, pad, piano, lead, rain, bell, comet
