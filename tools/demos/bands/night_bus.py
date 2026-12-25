# SPDX-License-Identifier: MPL-2.0
"""Night Bus, the eight tracks shared by Last Train and Rooftop: downtempo deep house.

Denim's 909-style drums under a round mono bass, Rhodes and organ for the chords, a vowel pad, and three voices on top
(a plucked hook, a breathy flute, a bell). Keep the same seats and sends on both songs, even where a player sits out.
Denim is no band's kit, so its eleven keys are written onto T1 (tools/gen_kits.py --xy), as Mirrorball does Sequin.

Denim's keys: 1 kick, 2 snare, 3 closed hat, 4 open hat, 5 clap, 6 low tom, 7 high tom, 8 conga, 9 shaker,
10 string, 11 FM blip.
"""
import subprocess
import sys

from songkit import FX1, FX2, ROOT, Slot, Song


def kit_knobs(kit: str) -> dict[str, str]:
    """a factory kit's keys as T1's knob lines (tools/gen_kits.py --xy), in order: each model before its knobs"""
    out = subprocess.run([sys.executable, str(ROOT / "tools/gen_kits.py"), "--xy", kit], capture_output=True,
                         text=True, check=True).stdout
    return {w[2]: w[3] for w in (ln.split() for ln in out.splitlines()) if w[:2] == ["knob", "1"]}


def night_bus(song: Song):
    kit = song.track(1, None, "Denim", level=104, **kit_knobs("Denim"))
    bass = song.track(2, "pulse bass", "the bass", params={"oct": 2}, vmode="mono", r=30, cut=62, level=106, pan=64,
                      send1=0, send2=4)
    rhodes = song.track(3, "e-piano", "Rhodes chords", r=56, level=92, pan=50, send1=10, send2=30)
    organ = song.track(4, "knot organ", "organ stabs", r=40, level=126, pan=78, send1=14, send2=26)
    pad = song.track(5, "vowel pad", "the pad", r=64, level=118, pan=64, send1=0, send2=50)
    pluck = song.track(6, "vowel pluck", "the hook", r=60, level=124, pan=72, send1=36, send2=24)
    flute = song.track(7, "ink flute", "the lead", vmode="mono", level=120, pan=56, send1=26, send2=44)
    bell = song.track(8, "turbo night", "the bell", r=80, level=122, pan=36, send1=40, send2=56)
    song.track(FX1, None, "FX I: the dotted-eighth delay", fx=Slot("delay", 110, 56, 42, mix=82))
    song.track(FX2, None, "FX II: the plate", fx=Slot("plate", 88, 68, 40, mix=82))
    return kit, bass, rhodes, organ, pad, pluck, flute, bell
