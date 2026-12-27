#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""VOX's fixtures for the C kernel and its engine seam (tests/host/vox_test.c, tests/host/synth_test.c), from the
float twin (tools/vox_twin.py): the steady cases' first twenty harmonics (dB relative to the strongest of them, down to
-40 dBc) and 0.5 s RMS; and the gestures' causal traces (the pitch in cents, the formants, the swell's gain) with the
swell and velocity's EFFORT lift on (Task 5: the C and the twin both carry them now).

The steady matrix: vowels u o a e i (VOWEL 0 32 64 96 127) x MIDI 45 57 69 81 x BODY 0 64 127, VIBRATO and HUMAN 0,
AIR 0; then AIR 64 on "a" (vowel 64) over the same MIDI and BODY rows; then SOFT, CLOSE and BODY past 127, each alone and
together (NEW). Effort 64, velocity 100, seed 12345, one fresh
note held 1.0 s; the window is 0.5 .. 1.0 s at 44,100 Hz.

The gesture traces, all rendered in the causal timing (the engine's; Task 5 never uses the score timing):
  causal     a fresh note with vibrato and HUMAN on: cents and F1..F3 a chunk (scoop, vibrato delay/fade, jitter,
             wander, formant wander)
  restrike   a fresh note then a re-strike at chunk 300 (seed 21, the re-strike's seed 22): cents (the re-strike
             restarts the draws and gestures while keeping the audio, filter, phase, table and knob-glide state)
  droop      a note released at chunk 500 against the held note: cents a chunk (the 15-cent droop, HUMAN-scaled)
  swell      a held note with HUMAN and VIBRATO 0: the gain a chunk (1.5 dB from the note's start over SWELL_RISE)
  glide      VOWEL stepped 0 -> 127 after chunk 5: F1..F3 a chunk (the chunk-rate knob glide)
  glide_body BODY stepped 0 -> 127 after chunk 5: F1..F3 a chunk (its formant glide)
  glide_effort EFFORT stepped 0 -> 127 after chunk 5: the rendered RMS window during the glide and settled
  velocity   velocity 127 against 64 at the same settings: the 16th harmonic's amplitude and its ratio (the lift on
             EFFORT)
  air        AIR 0 -> 64 at chunk 200 -> 0 at chunk 450: the wet-minus-dry measures (the switch's steps and the
             tracker's level at the breath's first chunk)
  legato     a VOX track's legato change and return to the held key (a fresh note 57, a legato 64 at chunk 400, a
             legato back to 57 at chunk 650), the same note held, and a legato to the same note 57: cents a chunk (no
             scoop, the vibrato's dip) at the synth's voice 0 seed (synth_init: 0x2545F491 * 1 + 1)
  legato_dense a legato change every 43 chunks (32nd notes at 120 BPM), 20 notes, VIBRATO at full (up to 15
             overlapping dips): cents a chunk
  restrike_synth  a VOX track's mono phrase (fresh 45, a re-strike to 48 at chunk 201): the post-re-strike cents a
                  chunk, the twin's two-event phrase at voice 0's seed (the re-strike is event 1, seed + 1); the
                  re-strike keeps the audio, filter, phase, table and knob-glide state and restarts the gestures
  uv run --with numpy python tools/vox_fixtures.py [tests/fixtures/vox_ref.json]
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import vox_twin as vt  # noqa: E402

OUT = ROOT / "tests" / "fixtures" / "vox_ref.json"
SEED = 12345
VELOCITY = 100
SECS = 1.0
T0, T1 = 0.5, 1.0
NHARM = 20
FLOOR_DBC = -40.0
SAMPLE_RATE = 44100
CH = 64
DT = CH / SAMPLE_RATE
VOWELS = (("u", 0), ("o", 32), ("a", 64), ("e", 96), ("i", 127))
MIDS = (45, 57, 69, 81)
BODIES = (0, 64, 127)
# (vowel, BODY, SOFT, CLOSE), each over MIDS
NEW = ((64, 64, 127, 0), (26, 64, 0, 127), (44, 64, 64, 64), (64, 152, 0, 0), (64, 200, 0, 0), (96, 200, 60, 0), (32, 200, 127, 127))
SYNTH_SEED = (0x2545F491 * 1 + 1) & 0xFFFFFFFF      # synth_init's voice 0 rng


def harmonic_amplitudes(y, f0):
    """the Hann-windowed amplitude of harmonics 1..NHARM of f0 over [T0, T1)"""
    a, b = int(T0 * SAMPLE_RATE), int(T1 * SAMPLE_RATE)
    seg = np.asarray(y[a:b], dtype=np.float64)
    t = np.arange(a, b, dtype=np.float64) / SAMPLE_RATE
    w = np.hanning(len(seg))
    ws = np.sum(w)
    amps = []
    for k in range(1, NHARM + 1):
        f = k * f0
        amps.append(2.0 * abs(np.sum(w * seg * np.exp(-2j * np.pi * f * t))) / ws)
    return amps


def sine_amp(y, f, t0, t1):
    """the Hann-windowed amplitude of a sinusoid at f over [t0, t1)"""
    a, b = int(t0 * SAMPLE_RATE), int(t1 * SAMPLE_RATE)
    seg = np.asarray(y[a:b], dtype=np.float64)
    t = np.arange(a, b, dtype=np.float64) / SAMPLE_RATE
    w = np.hanning(len(seg))
    return float(2.0 * abs(np.sum(w * seg * np.exp(-2j * np.pi * f * t))) / np.sum(w))


def effective_f0(midi):
    """the rendered pitch: the twin's lf0 = qm_log2(440 2^((midi - 69)/12)), 8 kHz clamp and 32-bit phase increment"""
    freq = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    f0 = min(vt.qm_exp2(vt.qm_log2(freq)), 8000.0)
    inc = int(f0 * (4294967296.0 / vt.SR))
    return inc * vt.SR / 4294967296.0


def knobs(**kw):
    d = dict(vowel=64.0, body=64.0, effort=64.0, vibrato=64.0, air=0.0, human=64.0)
    d.update(kw)
    return d


def secs_for(nch):
    return nch * CH / SAMPLE_RATE


def one(vowel, body, air, midi, soft=0, close=0):
    kn = dict(vowel=float(vowel), body=float(body), effort=64.0, vibrato=0.0, air=float(air), human=0.0,
              soft=float(soft), close=float(close))
    notes = [(0.0, SECS, midi, VELOCITY, "fresh")]
    y = vt.render(notes, kn, SECS, seed=SEED, timing="causal")
    a, b = int(T0 * SAMPLE_RATE), int(T1 * SAMPLE_RATE)
    rms = float(np.sqrt(np.mean(np.asarray(y[a:b], dtype=np.float64) ** 2)))
    f0 = effective_f0(midi)
    amps = harmonic_amplitudes(y, f0)
    top = max(amps)
    db = [round(20.0 * np.log10(max(x, 1e-12) / top), 4) for x in amps]
    return dict(vowel=vowel, body=body, air=air, soft=soft, close=close, midi=midi, f0=round(f0, 6),
                rms_db=round(20.0 * np.log10(max(rms, 1e-12)), 4), harm_db=db)


def trace(notes, kn, nch, seed):
    return vt.chunk_trace(notes, kn, secs_for(nch), seed=seed, timing="causal")


def flist(a):
    return [round(float(x), 6) for x in np.asarray(a).reshape(-1)]


def gestures():
    g = {}
    # a fresh note with every pitch gesture, vibrato and HUMAN on
    nch = 552
    tr = trace([(0.0, secs_for(nch), 57, 100, "fresh")], knobs(), nch, 11)
    g["causal"] = dict(seed=11, midi=57, vel=100, nch=nch, knobs=[64, 64, 64, 64, 0, 64],
                       cents=flist(tr["cents"]), f1=flist(tr["F1"]), f2=flist(tr["F2"]), f3=flist(tr["F3"]))
    # a re-strike at chunk 300: the twin's event index 1 gets seed 21 + 1
    nch, rc = 690, 300
    notes = [(0.0, rc * DT, 57, 100, "fresh"), (rc * DT, nch * DT, 64, 100, "restrike")]
    tr = trace(notes, knobs(), nch, 21)
    g["restrike"] = dict(seed=21, seed1=22, midi=57, midi1=64, vel=100, nch=nch, chunk=rc,
                         knobs=[64, 64, 64, 64, 0, 64], cents=flist(tr["cents"]))
    # the release droop: released at chunk 500 against the held note
    nch, rel = 827, 500
    kn = knobs(vibrato=0, human=64)
    rel_tr = trace([(0.0, rel * DT, 57, 100, "fresh")], kn, nch, 8)
    held_tr = trace([(0.0, nch * DT, 57, 100, "fresh")], kn, nch, 8)
    g["droop"] = dict(seed=8, midi=57, vel=100, nch=nch, chunk=rel, knobs=[64, 64, 64, 0, 0, 64],
                      cents=flist(rel_tr["cents"]), held_cents=flist(held_tr["cents"]))
    # the swell: HUMAN and VIBRATO 0 so the gain alone moves gsrc
    nch = 827
    tr = trace([(0.0, nch * DT, 57, 100, "fresh")], knobs(vibrato=0, human=0), nch, 9)
    g["swell"] = dict(seed=9, midi=57, vel=100, nch=nch, knobs=[64, 64, 64, 0, 0, 0],
                      gain=flist(tr["swell_gain"]))
    # VOWEL stepped 0 -> 127 after chunk 5: the glided vowel's formants
    nch, step = 345, 5
    kn = knobs(vowel=np.r_[np.full(step, 0.0), np.full(nch - step, 127.0)], human=0, vibrato=0)
    tr = trace([(0.0, secs_for(nch), 57, 100, "fresh")], kn, nch, 2)
    g["glide"] = dict(seed=2, midi=57, vel=100, nch=nch, step=step, knobs=[0, 64, 64, 0, 0, 0],
                      f1=flist(tr["F1"]), f2=flist(tr["F2"]), f3=flist(tr["F3"]))
    # BODY stepped 0 -> 127 after chunk 5: the glided body's formant scale
    nch, step = 345, 5
    kn = knobs(vowel=64, body=np.r_[np.full(step, 0.0), np.full(nch - step, 127.0)], effort=64, vibrato=0, human=0)
    tr = trace([(0.0, secs_for(nch), 57, 100, "fresh")], kn, nch, 2)
    g["glide_body"] = dict(seed=2, midi=57, vel=100, nch=nch, step=step, knobs=[64, 0, 64, 0, 0, 0],
                           f1=flist(tr["F1"]), f2=flist(tr["F2"]), f3=flist(tr["F3"]))
    # EFFORT stepped 0 -> 127 after chunk 5: the tilt's glide measured in the rendered RMS windows
    nch, step = 345, 5
    kn = knobs(vowel=64, body=64, effort=np.r_[np.zeros(step), np.full(nch - step, 127.0)], vibrato=0, human=0)
    y = vt.render([(0.0, secs_for(nch), 57, 100, "fresh")], kn, secs_for(nch), seed=3, timing="causal")
    w0, w1 = 10 * CH, 20 * CH                       # glide updates 6..15, about 47..79 % of the way
    s0, s1 = 120 * CH, 130 * CH                     # settled
    g["glide_effort"] = dict(seed=3, midi=57, vel=100, nch=nch, step=step, knobs=[64, 64, 0, 0, 0, 0],
                             t0=10, t1=20, settled_t0=120, settled_t1=130,
                             rms_db=20.0 * math.log10(float(np.sqrt(np.mean(
                                 np.asarray(y[w0:w1], dtype=np.float64) ** 2)))),
                             settled_db=20.0 * math.log10(float(np.sqrt(np.mean(
                                 np.asarray(y[s0:s1], dtype=np.float64) ** 2)))))
    # velocity 127 against 64: the 16th harmonic's amplitude through the shifted tilt
    kn = knobs(vowel=64, body=63.5, effort=63.5, vibrato=0, human=0)
    y127 = vt.render([(0.0, SECS, 57, 127, "fresh")], kn, SECS, seed=4, timing="causal")
    y64 = vt.render([(0.0, SECS, 57, 64, "fresh")], kn, SECS, seed=4, timing="causal")
    fk = 16.0 * effective_f0(57)
    amp127 = sine_amp(y127, fk, 0.2, 0.9)
    amp64 = sine_amp(y64, fk, 0.2, 0.9)
    g["velocity"] = dict(seed=4, midi=57, secs=SECS, knobs=[64, 63.5, 63.5, 0, 0, 0], t0=0.2, t1=0.9,
                         harm=16, freq=round(fk, 6), amp_127=amp127, amp_64=amp64,
                         ratio_db=20.0 * math.log10(amp127 / amp64))
    # AIR 0 -> 64 at chunk 200 -> 0 at chunk 450: the wet-minus-dry measures
    on, off = 200, 450
    secs = 1.0
    nch = math.ceil(int(round(secs * SAMPLE_RATE)) / CH)
    base = knobs(vowel=64, body=63.5, effort=63.5, vibrato=0, human=0, air=0)
    air = np.zeros(nch)
    air[on:off] = 64.0
    y0 = vt.render([(0.0, secs, 57, 100, "fresh")], base, secs, seed=6, timing="causal")
    y1 = vt.render([(0.0, secs, 57, 100, "fresh")], dict(base, air=air), secs, seed=6, timing="causal")
    diff = np.asarray(y1, dtype=np.float64) - np.asarray(y0, dtype=np.float64)

    def rms(a, b):
        return float(np.sqrt(np.mean(diff[int(a * SAMPLE_RATE):int(b * SAMPLE_RATE)] ** 2)))

    def local_dry(b):
        return float(np.sqrt(np.mean(np.asarray(y0[b - CH:b + CH], dtype=np.float64) ** 2)))

    step_on = abs(diff[on * CH] - diff[on * CH - 1])
    step_off = abs(diff[off * CH] - diff[off * CH - 1])
    first = rms(on * CH / SAMPLE_RATE, (on + 1) * CH / SAMPLE_RATE)
    later = float(np.median([rms(c * CH / SAMPLE_RATE, (c + 1) * CH / SAMPLE_RATE)
                             for c in range(on + 60, off - 20, 8)]))
    g["air"] = dict(seed=6, midi=57, vel=100, secs=secs, nch=nch, on=on, off=off,
                    knobs=[64, 63.5, 63.5, 0, 0, 0], first_rms=first, later_rms=later,
                    step_on_db=20.0 * math.log10(step_on / local_dry(on * CH)),
                    step_off_db=20.0 * math.log10(step_off / local_dry(off * CH)),
                    tail_max=float(np.max(np.abs(diff[(off + 80) * CH:]))))
    # a VOX track's legato change and return: the synth's voice 0 seed, default knobs, MIDI 57 -> 64 -> 57
    nch, chg, ret = 1300, 400, 650
    notes = [(0.0, chg * DT, 57, 100, "fresh"), (chg * DT, ret * DT, 64, 100, "legato"),
             (ret * DT, nch * DT, 57, 100, "legato")]
    tr = trace(notes, knobs(), nch, SYNTH_SEED)
    held_tr = trace([(0.0, nch * DT, 57, 100, "fresh")], knobs(), nch, SYNTH_SEED)
    same_notes = [(0.0, chg * DT, 57, 100, "fresh"), (chg * DT, nch * DT, 57, 100, "legato")]
    same_tr = trace(same_notes, knobs(), nch, SYNTH_SEED)
    g["legato"] = dict(seed=SYNTH_SEED, vel=100, nch=nch, change=chg, ret=ret,
                       knobs=[64, 64, 64, 64, 0, 64], cents=flist(tr["cents"]),
                       held_cents=flist(held_tr["cents"]), same_cents=flist(same_tr["cents"]))
    # a dense legato run: a change every 43 chunks (a 32nd note at 120 BPM), 20 notes, VIBRATO at full: up to 15
    # overlapping dips, past the previous 8-slot storage
    nch, step, nleg = 1500, 43, 20
    notes = [(0.0, step * DT, 57, 100, "fresh")]
    midi = 57
    for k in range(1, nleg):
        midi = 60 if k % 2 else 57
        t0 = k * step * DT
        t1 = (k + 1) * step * DT if k < nleg - 1 else nch * DT
        notes.append((t0, t1, midi, 100, "legato"))
    tr = trace(notes, knobs(vibrato=127), nch, 5)
    g["legato_dense"] = dict(seed=5, vel=100, nch=nch, step=step, nleg=nleg, midi0=57, midi1=60,
                             knobs=[64, 64, 64, 127, 0, 64], cents=flist(tr["cents"]))
    # a mono re-strike: the two-event phrase (fresh 45, re-strike 48 at chunk 201, voice 0's seed); the re-strike is
    # event 1 and draws seed + 1, as synth.c's event counter does
    nch, rc = 400, 201
    notes = [(0.0, rc * DT, 45, 100, "fresh"), (rc * DT, (rc + nch) * DT, 48, 100, "restrike")]
    tr = trace(notes, knobs(), rc + nch, SYNTH_SEED)
    g["restrike_synth"] = dict(seed=SYNTH_SEED, seed1=(SYNTH_SEED + 1) & 0xFFFFFFFF, midi0=45, midi=48,
                               vel=100, nch=nch, chunk=rc, knobs=[64, 64, 64, 64, 0, 64],
                               cents=flist(tr["cents"][rc:rc + nch]))
    return g


def main(argv):
    out = Path(argv[1]) if len(argv) > 1 else OUT
    cases = []
    for _name, vowel in VOWELS:
        for midi in MIDS:
            for body in BODIES:
                cases.append(one(vowel, body, 0, midi))
    for midi in MIDS:
        for body in BODIES:
            cases.append(one(64, body, 64, midi))
    for vowel, body, soft, close in NEW:
        for midi in MIDS:
            cases.append(one(vowel, body, 0, midi, soft, close))
    ref = dict(
        generated_by="tools/vox_fixtures.py (tools/vox_twin.py, causal, swell=True, vel_effort=True)",
        seed=SEED,
        velocity=VELOCITY,
        secs=SECS,
        window=[T0, T1],
        harmonics=NHARM,
        floor_dbc=FLOOR_DBC,
        cases=cases,
        gestures=gestures(),
    )
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(ref, indent=1) + "\n")
    print(f"vox_ref.json: {len(cases)} cases, {len(ref['gestures'])} gesture traces -> {out}")


if __name__ == "__main__":
    main(sys.argv)
