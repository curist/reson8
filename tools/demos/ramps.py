#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Ramps: one lock ramp on one parameter of every kind of target, a paragraph (two bars) each.

What it is for: the check of any change to when a lock's value reaches the engine (landing 3, the lock ramps once a
block; MOD's lanes in landing 6 reuse it). Render it with tools/demos/render.sh before and after the change and
compare the two WAVs with tools/ramp_compare.py: the click and the timing of each ramp, class by class.

The classes are the audit's (docs/reson8/61-lock-ramps.md §1): the ramp's parameter is the class's representative
there. Each paragraph holds a note (a kit: a kick and a hat, or a hat alone for a key's ramp) on its track, and a
pattern made with `.pattern(1, 50, 0, 100)` (a sixteenth a step, note length 50 %, no groove, lock shape 100) with two
locks on that parameter, step 1 and step 9: the value walks from one to the other over eight steps (a second at
120 BPM). Every other track rests. A choice class locks two adjacent choices, and its window runs half a second past
the ramp (the choice lands where the ramp ends). BRAIN's ramp is the LFO's amount on a kit the LFO is routed to, the
destination the kit's volume (a BRAIN ramp on a synth reaches nothing).

The voices play at full velocity, volume and level, and the filter is open, so that the 8 kHz band the click test
reads is well above the 16-bit WAV's own noise (tools/ramp_compare.py reports a row at the floor, and fails it where
judged).

Not here: S21, K9 and P1 (nothing reads them) and M1 (a MIDI track: no render shows its CCs); S18's VMODE and PORTA
(read at a note). Writes ramps.xy and build/ramps/ramps.json (per paragraph: class, what, track, parameter,
judged, start, end and tail in seconds from the PLAY: the ramp is start..end, the window runs to end + tail).
Run: uv run python tools/demos/ramps.py [--check]"""
import json

from songkit import ROOT, Song, drums, notes, rest

BPM = 120
PARA_BARS = 2
PARA_S = PARA_BARS * 4 * 60 / BPM            # a paragraph's seconds
RAMP_S = 8 * 15 / BPM                         # eight sixteenths
LO, HI = 10, 110

song = Song("ramps", "Ramps: one lock ramp on each kind of target", BPM, project="ramps", band="strings",
            about=["Each paragraph ramps one parameter of one class from 10 to 110 over eight steps.",
                   "tools/ramp_compare.py compares two renders of it (docs/reson8/61-lock-ramps.md)."])

LOUD = dict(a=0, d=64, s=127, r=64, volume=127, cut=127, res=0)     # a sustained, open voice at full volume
LFO = dict(ltype=1, lspeed=60, ldest=2, lx=0)                      # a wave LFO on the cutoff (S19)
sy = {n: song.track(n, p, about, params={**LOUD, **extra}, level=127, pan=64)
      for n, p, about, extra in [
          (2, "violin", "felt (hybrid)", {}),
          (3, "bell", "pm", {"x2": 0, "e4": 0}),
          (4, "pulse lead", "pulse, an LFO on its cutoff", {**LFO, "cut": 95}),
          (5, "wave lead", "lofi", {"cut": 90}),
          (6, "frames", "frames, Insert 1 off, Insert 2 a chorus",
           {"ctype": 1, "camt": 70, "cmix": 0, "i2ef": 10, "i2mix": 90}),
          (7, "moon", "h1", {}),
      ]}
# The kit rows sound the FM model (9), the only drum model with no noise in it (no draw from the voice's generator:
# the other models' noise count follows the stretch call lengths, so a hit is not the same samples when the stretches
# are cut differently: record 61 §2). Its key's randomness is 0.
FM_KEY = {"model": 9, "random": 0, "k2": 23, "k3": 127, "k4": 88, "pan": 64, "volume": 100, "mode": 0, "decay": 127}
kit = song.track(1, about="the kit: the dynamic filter and the character in", level=127,
                 params={"ftype": 5, "cut": 50, "res": 20, "fenv": 20, "ktrk": 55, "ctype": 3, "camt": 100, "cmix": 0,
                         **{f"d1.{k}": v for k, v in {**FM_KEY, "k1": 40}.items()},
                         **{f"d3.{k}": v for k, v in {**FM_KEY, "k1": 93}.items()}})
keys = song.track(8, about="a second kit: a hat's own values", level=127,
                  params={"engine": 1, **{f"d3.{k}": v for k, v in {**FM_KEY, "k1": 93}.items()},
                                                           "d3.cut": 90, "d3.res": 0, "d3.fenv": 64, "d3.ftype": 1})
cond = song.track(9, about="BRAIN: a rising-ramp LFO (type 3, so its value is -1 at the start) on the kit's volume", params={"ltype": 3, "lspeed": 60, "ldest": 4,
                                                                         "lx": 1, "lx2": 0})

HOLD = notes([(0, 0, 30, 127, "C5")], bars=PARA_BARS)
HOLD_LO = notes([(0, 0, 30, 127, "C4")], bars=PARA_BARS)      # (pm's alias caps leave a high note no index to ramp)
KICK_HAT = drums(PARA_BARS, s1="x...x...x...x...", s3="..X...X...X...X.")
HAT = drums(PARA_BARS, s3="X.X.X.X.X.X.X.X.")
paras: list[dict] = []
KICK_HAT_AT = sorted([0.5 * k for k in range(8)] + [0.25 + 0.5 * k for k in range(8)])   # (seconds from the start)
HAT_AT = [0.25 * k for k in range(16)]
OPT = (1, 50, 0, 100)


def ramp(clip, param: str, lo: int = LO, hi: int = HI):
    return clip.lock(0, param, lo).lock(8, param, hi).pattern(*OPT)


def para(cls: str, trk, param: str, judged: bool, clip, extra=(LO, HI), tail: float = 0.0, plays=None,
         hits=None, lag_model_db=None) -> None:
    start = len(paras) * PARA_S
    song.part(cls.split()[0].lower(), PARA_BARS, plays or {trk: ramp(clip, param, *extra)}, about=cls)
    paras.append({"class": cls.split()[0], "what": cls, "track": (trk or cond).n, "param": param, "judged": judged,
                  "start": start, "end": start + RAMP_S, "tail": tail, "hits": hits or [],
                  **({"lag_model_db": lag_model_db} if lag_model_db is not None else {})})


# judged: glides, ramps a chunk, read once a block; not judged: steps, choices
# B1 is the first paragraph: the shared LFO's phase is the sum of what each stretch added (a stretch without a chunk
# boundary adds a whole chunk, synth.c glfo_prepare), so it drifts between builds with the stretch cuts, 0.3 cycle in two
# minutes: the later it is played, the more its LFO phase differs (record 61 §2)
para("B1 BRAIN LFO amount", None, "lamt", True, KICK_HAT, lag_model_db=-30.5,
     plays={kit: KICK_HAT.pattern(*OPT), cond: ramp(rest(PARA_BARS), "lamt", 64, 127)}, hits=KICK_HAT_AT)
F, PM, PU, LF, FR, H1 = (sy[n] for n in (2, 3, 4, 5, 6, 7))
para("S1 filter cutoff", F, "cut", True, HOLD, (20, 120))
para("S2 filter resonance", PU, "res", True, HOLD, (0, 127))
para("S3 filter envelope amount", PU, "fenv", False, HOLD)
# (S5 and B1: the designed once-a-block lag on a steep taper, the delay model of ramp_compare's docstring, record 61 §2.1;
# S4 passes -40 dB without an allowance)
para("S4 volume", F, "volume", True, HOLD)
para("S5 track level", F, "level", True, HOLD, lag_model_db=-36.9)
para("S6 send 1", F, "send1", False, HOLD)
para("S7 sustain level", F, "s", False, HOLD, (40, 127))
para("S8 felt tone", F, "e2", False, HOLD)
para("S9 pm bright", PM, "e1", False, HOLD_LO)
para("S10 pulse width", PU, "e1", False, HOLD)
para("S11 lofi tone", LF, "e4", True, HOLD)
para("S12 lofi chip", LF, "e1", False, HOLD, (0, 1), 0.5)
para("S13 frames ripple", FR, "e3", True, HOLD)
para("S14 frames table", FR, "e1", False, HOLD, (0, 1), 0.5)
para("S15 h1 glow", H1, "e1", True, HOLD)
para("S16a pulse saw", PU, "x4", False, HOLD)
para("S16b pm keyscale", PM, "x2", False, HOLD)
para("S16c lofi crush", LF, "x1", False, HOLD)
para("S17 filter type", PU, "ftype", False, HOLD, (2, 3), 0.5)
para("S18 octave", F, "oct", False, HOLD, (2, 3), 0.5)
para("S19 LFO amount", PU, "lamt", False, HOLD, (64, 127))
para("S20 insert 1 mix", FR, "cmix", True, HOLD)
para("S20b insert 2 knob", FR, "i2k1", False, HOLD)
para("K1 kit level", kit, "level", True, KICK_HAT, hits=KICK_HAT_AT)
para("K2 kit bus filter", kit, "ktrk", False, KICK_HAT, (127, 40), hits=KICK_HAT_AT)
para("K3 kit filter type", kit, "ftype", False, KICK_HAT, (4, 5), 0.5, hits=KICK_HAT_AT)
para("K4 key pan", keys, "d3.pan", True, HAT, hits=HAT_AT)
para("K5 key send 1", keys, "d3.send1", False, HAT, hits=HAT_AT)
para("K6 key filter", keys, "d3.cut", False, HAT, (60, 127), hits=HAT_AT)
para("K7 key model knob", keys, "d3.k1", False, HAT, hits=HAT_AT)
para("K8 kit character mix", kit, "cmix", False, KICK_HAT, hits=KICK_HAT_AT)

song.order(*song.parts)

if __name__ == "__main__":
    song.main()
    out = ROOT / "build/ramps"
    out.mkdir(parents=True, exist_ok=True)
    (out / "ramps.json").write_text(json.dumps({"bpm": BPM, "paragraph_s": PARA_S, "ramps": paras}, indent=1))
    print(f"build/ramps/ramps.json: {len(paras)} ramps")
