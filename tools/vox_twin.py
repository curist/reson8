#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""VOX's float twin: the spike's voice layer and source-filter core (the VOX spike's build/vox-round/voice.py and
eng_sf.py) reduced to the engine's form (spec docs/superpowers/specs/2026-12-20-vox-source-filter-design.md §6, §8
step 2).

    render(notes, knobs, secs, seed, timing="score"|"causal", swell=True, vel_effort=True, porta=None)
        -> float32 at 44,100 Hz
    chunk_trace(...) -> per-chunk controls (pitch cents, the vibrato's depth and phase, the swell's gain, F1..F3)
    gesture(name, params, t) -> one gesture's curve alone (the parity check's)
    envelope(notes, secs) -> the score timing's raised-cosine attack/release, for a caller supplying it to causal
    tools/vox_twin.py --alias [--read linear|cubic]
        the glottal table's alias search (Task 2): one fixed Q15 scale over gen_vox's candidate lengths, ceilings and
        read, the steady held "a"'s line per adjacent level pair, the chain's DP for the smallest passing table, then
        the selected winner's full MIDI 33-84 confirmation at its production Q15 scale through render, which must
        pass before a winner is announced (needs scipy; the tests need numpy alone)

notes: [(t0, t1, midi, vel, kind)], kind one of "fresh", "restrike", "legato" (a restrike restarts the draws,
        gestures, scoop and vibrato delay while keeping the audio, filter, phase, table and knob-glide state, as
        vox_note's VOX_RESTRIKE).
knobs: {vowel, body, effort, vibrato, air, human}, 0..127 each, a scalar or a per-chunk array (or an (nchunks, 6)
array). VOWEL, BODY and EFFORT are glided at the chunk rate (vox.c's own VOX_BRIGHT_SLEW; E_GLIDE's VOX entry is 0);
VIBRATO, HUMAN and AIR step. Velocity (1..127) adds VOX_VEL_EFFORT knob units of EFFORT at 127 and none at 64; the
level is the amp path's.

Everything the C runs at a chunk is here at a chunk (64 output frames = 32 half-rate samples at 22,050 Hz): the source
is the Q15 table tools/gen_vox.py makes (two neighbouring levels, the chosen read, crossfaded), the tilt is a one-pole at
BODY's corner moved by EFFORT (+-1 octave), the three parallel resonators use qm_* forms (qm_exp2, qm_decay,
qm_res_cos, qm_rsqrt, qm_coef, qm_sin_turns) in Python, and the output is the linear half-sample x2.

Two timings over one set of gesture curves: "score" is the spike's (it sees the future: the legato glide starts 30 ms
before the change with a smoothstep, the droop 50 ms before the release, the vibrato's dip 0.45 s before the change,
and the swell's rise is the note's length over the spike's [n0 - 0.05, n1 - 0.05) window; it also carries the
spike's raised-cosine attack/release), "causal" is the engine's (each gesture starts at its event; the swell a fixed
rise of SWELL_RISE seconds from the note's start; the attack and release are the caller's, and the caller supplies
the voice-path portamento: porta=None or 0 is immediate, a duration in seconds (or a per-transition sequence) gives
the track's glide_k, and "drawn" asks for the spike-style per-transition draw). Each legato transition's glide time
is drawn from its own LCG stream (glrng, seeded at the fresh note) so a legato change does not shift the jitter,
wander, shimmer and drift draws; the fresh note's and each chunk's draws are vox.c's crng order: the five note draws
leave the state the first chunk's eight draws continue from.
"""
import math
import struct
import sys
from functools import lru_cache
from pathlib import Path

import numpy as np

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import gen_vox  # noqa: E402

OUT_SR = 44100
SR = 22050
CHUNK = 64
HALF = CHUNK // 2
DT = CHUNK / OUT_SR                     # a chunk's seconds (32 / 22050)
VOX_OUT = 0.75
VOX_LOG2_220 = 7.78135971
VOX_LOG2_32 = 5.0
VOX_LOG2_4500 = 12.1357092
VOX_LOG2_TILT_SPAN = -1.169925
MIDI_CENTS_OFFSET = 6900.0 - 1200.0 * math.log2(440.0)   # Hz-log2 cents -> MIDI cents (A4 = 6900)
ALIAS_SR = 44100.0                      # the alias line's measure: the VOX spike's (one second from 2 s, Blackman window,
ALIAS_T0 = 2.0                          # the strongest non-harmonic line under 11 kHz against the strongest harmonic)
ALIAS_SECS = 1.0
ALIAS_MIDI = range(33, 85)              # 55 Hz to 1,047 Hz, every semitone
ALIAS_GATE_DBC = -60.0
BRIGHT_SLEW = 0.10                      # vox.c's VOX_BRIGHT_SLEW: a chunk's share of the way to a knob's target
SLEW_SNAP = 0.002
VOX_VEL_EFFORT = 8.0                    # knob units (of 127) from velocity 64 to 127
DROOP_TIME = 0.10                       # the causal droop's rise from the release event (seconds)
SWELL_RISE = 1.0                        # the causal swell's fixed rise from the note's start (seconds)
DIP_HALF = 0.45                         # the vibrato dip's half-width (seconds)
ATTACK = 0.09                           # the score timing's raised-cosine attack (within the spike's 70-110 ms)
GLIDE_LEAD = 0.03                       # score timing: the smoothstep glide starts this long before the change
DROOP_LEAD = 0.05                       # score timing: the droop starts this long before the release
SWELL_EDGE = 0.05                       # score timing: the long-note swell window shifts this much earlier

# the drawn parameters' ranges (the spike's stated ranges) and the gesture gains
SCOOP_DEPTH = (30.0, 80.0)              # cents
SCOOP_TIME = (0.05, 0.10)               # seconds
GLIDE_TIME = (0.07, 0.11)               # seconds, one legato transition
VIB_DELAY = (0.25, 0.40)                # seconds
VIB_FADE = (0.30, 0.50)                 # seconds
G_VIB_RATE = 1.66                       # x the filtered draw's rms (0.05 rms at 5.5 Hz)
G_VIB_DEPTH = 4.97                      # x the filtered draw's rms (0.15 rms)
G_JITTER = 20.6                         # cents x the filtered draw's rms (4 cents rms)
G_JIT_CLIP = 15.0                       # cents
G_WANDER = 128.0                        # cents x the filtered draw's rms (5 cents rms)
G_SHIMMER = 0.249                       # linear x the filtered draw's rms (0.35 dB rms)
G_FWANDER = 0.70                        # log2 Hz x the filtered draw's rms (1.2 % rms)

# gen_vox.py's host coefficients for the chunk-rate one-poles and the breath's filters
_chunk = HALF / SR
K_TRACK = 1.0 - math.exp(-_chunk / 0.060)
K_JIT = 1.0 - math.exp(-2.0 * math.pi * 25.0 * _chunk)
K_SHIM = 1.0 - math.exp(-2.0 * math.pi * 18.0 * _chunk)
K_WAN = 1.0 - math.exp(-2.0 * math.pi * 1.0 * _chunk)
K_FWAN = 1.0 - math.exp(-2.0 * math.pi * 0.4 * _chunk)
K_DRIFT = 1.0 - math.exp(-2.0 * math.pi * 0.6 * _chunk)
HP_A = math.exp(-2.0 * math.pi * 400.0 / SR)
_LP = gen_vox.biquad_lp(6000.0, 0.7071)
LP_G, LP_K1, LP_K2 = _LP

# the vowels in gen_vox's order (u o a e i), as log2 F1..F3, BW1..BW3, linear levels
VOWEL_TABLE = [[math.log2(x) for x in f] + list(bw) + [10.0 ** (d / 20.0) for d in db]
               for _n, f, bw, db in gen_vox.VOWELS]

# qm_* errors (qmath.h's stated bounds, for the tests and parity)
QM_EXP2_REL = 1.01e-4
QM_LOG2_ABS = 6e-6
QM_SIN_ABS = 4.7e-7
QM_RES_COS_ABS = 1.8e-6
QM_RSQRT_REL = 6.5e-4
QM_DEV_REL = 3.5e-4


# ------------------------------------------------------------------ qm_* in Python (qmath.h's host forms) ---
def qm_exp2(x):
    """2^x: qmath.h's degree-3 on the rounded fraction; rel 1.01e-4, exactly 1 at 0; 0 below -126, 2^126 above"""
    if not x >= -126.0:
        return 0.0
    x = x if x < 126.0 else 126.0
    n = math.floor(x + 0.5)
    f = x - n
    return (1.0 + f * (0.69328290 + f * (0.24221037 + f * 0.055008581))) * (2.0 ** int(n))


def qm_exp(x):
    return qm_exp2(x * 1.44269504)


def qm_log2(x):
    """log2 x for x > 0 (x <= 0 gives -127): two atanh terms, abs 6e-6, exactly 0 at 1 and powers of two"""
    if x <= 0.0:
        return -127.0
    m = math.frexp(x)
    mant, e = m[0] * 2.0, m[1] - 1
    if mant > 1.41421356:
        mant *= 0.5
        e += 1
    t = (mant - 1.0) / (mant + 1.0)
    return e + t * (2.8852286 + 0.98353336 * t * t)


def qm_sin_turns(t):
    """sin 2 pi t: x (1/4 - x^2) g(x^2), rel 5.3e-7, exactly 0 at whole and half turns"""
    x = t - math.floor(t + 0.5)
    x2 = x * x
    return x * (0.25 - x2) * (25.132732 + x2 * (-64.834283 + x2 * (67.032527
                                                                    + x2 * (-38.032263 + x2 * 12.015363))))


def qm_res_cos(t):
    """cos 2 pi t as 1 - 2 sin^2(pi t): the deviation form, abs 1.8e-6"""
    s = qm_sin_turns(0.5 * t)
    return 1.0 - 2.0 * s * s


def qm_expm1(x):
    """e^x - 1 with the deviation kept relative: series under |x| 0.25, else qm_exp - 1; rel 3.5e-4 of the deviation"""
    if -0.25 < x < 0.25:
        return x * (1.0 + x * (0.5 + x * (0.16666667 + x * 0.041666668)))
    return qm_exp(x) - 1.0


def qm_coef(a):
    """1 - e^-a, a one-pole's coefficient; rel 3.5e-4 of itself"""
    return -qm_expm1(-a)


def qm_decay(a):
    """e^-a with its deviation from 1 kept: rel 3.5e-4 of 1 - k"""
    return 1.0 + qm_expm1(-a)


def qm_rsqrt(x):
    """1 / sqrt x: Kadlec's seed and one Newton step, rel 6.5e-4"""
    b = struct.unpack("<I", struct.pack("<f", float(x)))[0]
    b = (0x5F1FFFF9 - (b >> 1)) & 0xFFFFFFFF
    y = struct.unpack("<f", struct.pack("<I", b))[0]
    return y * (0.70395225 * (2.38924456 - x * y * y))


def qm_sqrt(x):
    return 0.0 if x <= 0.0 else x * qm_rsqrt(x)


# ------------------------------------------------------------------ the voice's LCGs (vox.c's constants) ---
class Lcg:
    """vox.c's LCG: uniform in [-1, 1) (bip) and [0, 1) (uni), a 32-bit unsigned state"""
    __slots__ = ("state",)

    def __init__(self, state):
        self.state = int(state) & 0xFFFFFFFF

    def u32(self):
        self.state = (self.state * 1664525 + 1013904223) & 0xFFFFFFFF
        return self.state

    def bip(self):
        s = self.u32()
        v = s - (1 << 32) if s >= (1 << 31) else s
        return v * (1.0 / 2147483648.0)

    def uni(self):
        return 0.5 + 0.5 * self.bip()


def crng_seed(seed):
    return (int(seed) * 2654435761 + 1) & 0xFFFFFFFF


def nrng_seed(seed):
    return (int(seed) * 40503 + 7777) & 0xFFFFFFFF


def glrng_seed(seed):
    return (int(seed) * 2654435761 + 0x9E3779B9) & 0xFFFFFFFF


def _span_draw(rng, span):
    """one uniform draw in [lo, hi) from the voice's LCG (vox.c's vx_uni form)"""
    return span[0] + (span[1] - span[0]) * rng.uni()


def note_draws(seed):
    """a fresh note's five draws (vox_note's order) and the LCG state after them: crng is the state the C kernel
    leaves after vdl, vfd, vph, sc, sd, ready for the first chunk's eight noise draws"""
    r = Lcg(crng_seed(seed))
    d = dict(crng0=crng_seed(seed), nrng=nrng_seed(seed))
    d["vdl"] = _span_draw(r, VIB_DELAY)
    d["vfd"] = _span_draw(r, VIB_FADE)
    d["vph"] = r.uni()
    d["sc"] = _span_draw(r, SCOOP_DEPTH)
    d["sd"] = _span_draw(r, SCOOP_TIME)
    d["crng"] = r.state
    return d


def glide_draw(seed, index=0):
    """one legato transition's drawn glide time (seconds), the index-th transition of the fresh note's segment"""
    rng = Lcg(glrng_seed(seed))
    gl = 0.0
    for _ in range(index + 1):
        gl = _span_draw(rng, GLIDE_TIME)
    return gl


# ------------------------------------------------------------------ shared gesture curves ---
def smoothstep(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


def smooth_max(a, b):
    """the cheap smooth maximum the F1 rule uses: 0.5 (a + b + |a - b|) (no powers)"""
    return 0.5 * (a + b + abs(a - b))


def glide_to(prev, target):
    """vox.c's chunk-rate knob glide (VOX_BRIGHT_SLEW as BRIGHT_SLEW, snapping under SLEW_SNAP)"""
    d = target - prev
    if -SLEW_SNAP < d < SLEW_SNAP:
        return target
    return prev + d * BRIGHT_SLEW


def gesture(name, params, t):
    """one gesture's curve alone, t in seconds from its start:
    glide       {"cents", "dur"}       the smoothstep transition (cents)
    scoop       {"depth", "dur"}       -depth (1 - smoothstep(t/dur)) (cents)
    vibrato     {"delay", "fade"}      smoothstep((t - delay)/fade), 0..1 (alias vibrato_delay)
    vibrato_dip {"half"}               1 - 0.5 raised_cos over a 2*half window (1 at start, 0.5 at half, 1 after)
    droop       {"depth", "dur"}       -depth smoothstep(t/dur) (cents)
    swell       {"depth", "rise"}      depth smoothstep(t/rise) (dB)
    """
    sc = np.ndim(t) == 0
    x = np.asarray(t, dtype=float)
    if name == "glide":
        y = params["cents"] * smoothstep(x / params["dur"])
    elif name == "scoop":
        y = -params["depth"] * (1.0 - smoothstep(x / params["dur"]))
    elif name in ("vibrato", "vibrato_delay"):
        y = smoothstep((x - params["delay"]) / params["fade"])
    elif name == "vibrato_dip":
        w = params.get("half", DIP_HALF)
        u = (x - w) / w
        amt = np.where(np.abs(u) < 1.0, 0.5 * (1.0 + np.cos(np.pi * u)), 0.0)
        y = 1.0 - 0.5 * amt
    elif name == "droop":
        y = -params["depth"] * smoothstep(x / params["dur"])
    elif name == "swell":
        y = params.get("depth", 1.5) * smoothstep(x / params["rise"])
    else:
        raise ValueError(f"vox_twin.gesture: unknown gesture {name!r}")
    return float(y) if sc else y


def _blocks(raw, read):
    """each level's guarded Q15 block for the read: a periodic wrap's guards, [last] before and [first] (linear) or
    [first, second] (cubic) after, so the sample at index ia is block[ia + 1] either way"""
    if read == "cubic":
        return [[lv[-1]] + lv + [lv[0], lv[1]] for lv in raw]
    return [[lv[-1]] + lv + [lv[0]] for lv in raw]


def _read_guarded(block, ia, frac, read):
    """one level's sample at integer index ia and Q15 fraction frac, the C's integer read (linear, or the 4-point
    cubic Hermite), with the block's guards giving the periodic wrap; the single arithmetic shared by read_level
    (scalar ints) and _read_seq (NumPy int64 blocks and index/fraction arrays)"""
    if read == "cubic":
        pm, p0, p1, p2 = block[ia], block[ia + 1], block[ia + 2], block[ia + 3]
        c1 = p1 - pm
        c2 = 2 * pm - 5 * p0 + 4 * p1 - p2
        c3 = p2 - pm + 3 * (p0 - p1)
        s = (frac * c3) >> 15
        s = (frac * (s + c2)) >> 15
        s = (frac * (s + c1)) >> 15
        return p0 + ((s + 1) >> 1)
    p0, p1 = block[ia + 1], block[ia + 2]
    return p0 + (((p1 - p0) * frac) >> 15)


def read_level(block, ia, frac, read):
    """one level's sample at integer index ia and Q15 fraction frac, the C's integer read (linear, or the 4-point
    cubic Hermite), with the block's guards giving the periodic wrap"""
    return int(_read_guarded(block, ia, frac, read))


@lru_cache(maxsize=None)
def _table_cached(read, lens, ceils):
    tab = gen_vox.make_table(read=read, lens=lens, ceils=ceils)
    flow = tuple(gen_vox.flow(i / 64.0) for i in range(64))
    return _blocks(tab["raw"], tab["read"]), tuple(tab["bits"]), tab["gain"], flow, tab["read"]


def _table(read=None, lens=None, ceils=None):
    """the chosen Q15 glottal table (gen_vox.make_table), or a candidate's (read, lengths, ceilings) at its
    production Q15 scale: each level's guarded block, the lengths' log2, the gain back to the fundamental's
    amplitude 1, the 64-point flow and the read"""
    if read is None:
        read = gen_vox.READ
    if lens is None:
        lens = tuple(n for _, n in gen_vox.LEVELS)
    if ceils is None:
        ceils = tuple(gen_vox.CEILINGS)
    return _table_cached(read, tuple(lens), tuple(ceils))


# ------------------------------------------------------------------ knobs and notes ---
BODY_HI = 200.0                       # (vox.h VOX_BODY_HI: BODY goes on past 127)
_KNOB_DEFAULTS = dict(vowel=64.0, body=64.0, effort=64.0, vibrato=64.0, air=0.0, human=64.0, soft=0.0, close=0.0)
_KNOB_ORDER = ("vowel", "body", "effort", "vibrato", "air", "human", "soft", "close")


def _knob_arrays(knobs, nchunks):
    out = {}
    if isinstance(knobs, dict):
        for k in _KNOB_ORDER:
            v = knobs.get(k, _KNOB_DEFAULTS[k])
            a = np.asarray(v, dtype=float)
            if a.ndim == 0:
                a = np.full(nchunks, float(a))
            else:
                a = a.reshape(-1)
                if a.size == 1:
                    a = np.full(nchunks, float(a[0]))
                elif a.size < nchunks:
                    raise ValueError(f"knob {k}: {a.size} per-chunk values for {nchunks} chunks")
                else:
                    a = a[:nchunks]
            out[k] = np.clip(a, 0.0, BODY_HI if k == "body" else 127.0)
        return out
    arr = np.asarray(knobs, dtype=float)      # (the first six, in _KNOB_ORDER: soft and close at 0)
    rest = {k: np.zeros(nchunks) for k in _KNOB_ORDER[6:]}
    if arr.ndim == 1 and arr.size == 6:
        return {**{k: np.full(nchunks, float(arr[i])) for i, k in enumerate(_KNOB_ORDER[:6])}, **rest}
    if arr.ndim == 2:
        if arr.shape[1] == 6:
            arr = arr[:nchunks]
        elif arr.shape[0] == 6:
            arr = arr[:, :nchunks].T
        else:
            raise ValueError("knobs array must be (nchunks, 6) or (6, nchunks)")
        return {**{k: np.asarray(arr[:, i], float) for i, k in enumerate(_KNOB_ORDER[:6])}, **rest}
    raise ValueError("knobs must be a dict or an (nchunks, 6) array")


def _segments(notes):
    """segments of fresh/restrike notes followed by tied legato notes
    -> list of dicts: fresh (note index), start, end, rel, notes"""
    segs = []
    cur = None
    for i, n in enumerate(notes):
        kind = n[4]
        if kind in ("fresh", "restrike") or cur is None:
            cur = dict(fresh=i, start=n[0], end=n[1], notes=[i], start_chunk=None)
            segs.append(cur)
        else:
            cur["notes"].append(i)
            cur["end"] = n[1]
    for j, s in enumerate(segs):
        if j + 1 < len(segs):
            rel = min(0.22, (segs[j + 1]["start"] - s["end"]) * 0.95)
        else:
            rel = 0.28
        s["rel"] = max(rel, 0.0)
    return segs


def _note_chunk(t0):
    c = int(math.ceil(t0 / DT - 1e-9))
    return c if c > 0 else 0


def envelope(notes, secs):
    """the score timing's raised-cosine attack (ATTACK seconds) and release (the spike's gap-derived rule), per
    output sample; the caller may apply it to a causal render as the voice path's amp envelope would"""
    n = int(round(secs * OUT_SR))
    t = np.arange(n) / OUT_SR
    env = np.zeros(n)
    segs = _segments(notes)
    for si, s in enumerate(segs):
        a, e = s["start"], s["end"]
        rel = s["rel"]
        att = np.where(t < a, 0.0, np.where(t < a + ATTACK, 0.5 * (1.0 - np.cos(np.pi * (t - a) / ATTACK)), 1.0))
        if rel > 0.0:
            re = np.where(t < e, 1.0, np.where(t < e + rel, 0.5 * (1.0 + np.cos(np.pi * (t - e) / rel)), 0.0))
        else:
            re = (t < e).astype(float)
        env = np.maximum(env, att * re)
    return env


# ------------------------------------------------------------------ the control pass ---
def _compute(notes, knobs, secs, seed, timing, swell, vel_effort, porta=None, table=None):
    if timing not in ("score", "causal"):
        raise ValueError(f"timing must be 'score' or 'causal', not {timing!r}")
    notes = [tuple(n) for n in notes]
    for n in notes:
        if len(n) != 5 or n[4] not in ("fresh", "restrike", "legato"):
            raise ValueError(f"bad note {n!r} (expected (t0, t1, midi, vel, kind))")
    nframes = int(round(secs * OUT_SR))
    nchunks = (nframes + CHUNK - 1) // CHUNK if nframes > 0 else 0
    ka = _knob_arrays(knobs, nchunks)
    levels, bits, gain, flow, read = _table(*(table or ()))
    nlevel = len(bits)

    events = []
    for i, (t0, t1, midi, vel, kind) in enumerate(notes):
        events.append(dict(i=i, t0=t0, t1=t1, midi=midi, vel=vel, kind=kind,
                           chunk=_note_chunk(t0), fresh=kind in ("fresh", "restrike")))
    events.sort(key=lambda e: (e["chunk"], e["i"]))
    by_chunk = {}
    for ev in events:
        by_chunk.setdefault(ev["chunk"], []).append(ev)

    segs = _segments(notes)
    seg_of_note = {}
    for si, s in enumerate(segs):
        for ni in s["notes"]:
            seg_of_note[ni] = si
        for ev in events:
            if ev["i"] == s["fresh"]:
                ev["fresh"] = True
    for ev in events:
        ev["seg"] = seg_of_note[ev["i"]]

    # the legato transitions and their glide times, drawn from each fresh note's own glrng stream (independent of
    # the render's horizon, so a prefix render still has the parameters of a transition the score anticipates)
    all_trans = []
    if timing == "score" and porta not in (None, False):
        raise ValueError("porta applies to causal timing only (score timing carries the spike's drawn glide)")
    for s in segs:
        s["trans"] = []
        lr = Lcg(glrng_seed(int(seed) + s["fresh"]))
        for k in range(1, len(s["notes"])):
            ni = s["notes"][k]
            ev = next(e for e in events if e["i"] == ni)
            prev = notes[s["notes"][k - 1]]
            tr = dict(note=ni, t0=ev["t0"], t1=ev["t1"], midi=ev["midi"], prev_midi=prev[2],
                      gl=_span_draw(lr, GLIDE_TIME), chunk=ev["chunk"])
            s["trans"].append(tr)
            all_trans.append(tr)
    # the causal caller's portamento: None/0 = immediate (no voice-path portamento); "drawn" = the spike-style
    # per-transition draw; a scalar or a sequence gives the track's glide duration(s) in seconds
    if timing == "causal":
        if porta is None or porta is False:
            durs = [0.0] * len(all_trans)
        elif isinstance(porta, str):
            if porta != "drawn":
                raise ValueError(f"porta: unknown mode {porta!r}")
            durs = [tr["gl"] for tr in all_trans]
        elif np.ndim(porta) == 0:
            durs = [float(porta)] * len(all_trans)
        else:
            arr = [float(x) for x in np.asarray(porta, dtype=float).reshape(-1)]
            if len(arr) == 1:
                arr = arr * len(all_trans)
            if len(arr) != len(all_trans):
                raise ValueError(f"porta: expected {len(all_trans)} durations for the legato transitions, got {len(arr)}")
            durs = arr
        for tr, dur in zip(all_trans, durs):
            tr["porta"] = dur
            tr["glide_k"] = qm_coef(DT / dur) if dur > 0.0005 else 1.0
    else:
        for tr in all_trans:
            tr["porta"] = tr["gl"]
            tr["glide_k"] = 1.0
    trans_by_note = {tr["note"]: tr for tr in all_trans}

    # --- pass 1: parameter draws in the C's order (event draws, then each chunk's eight noise draws) ---
    jit = wan = shim = vdr = ddr = 0.0
    fw = [0.0, 0.0, 0.0]
    started = False
    crng = None
    ev_draws = {}
    fresh_chunk = {}                      # fresh event index -> chunk
    active = np.zeros(nchunks, bool)
    reset = np.zeros(nchunks, bool)       # a fresh note: cold audio/filter/phase/tracker reset
    restrike = np.zeros(nchunks, bool)    # a re-strike: draws and gestures reset, audio state kept
    nrng_reset = np.zeros(nchunks, np.int64)
    arr_jit = [0.0] * nchunks
    arr_wan = [0.0] * nchunks
    arr_shim = [0.0] * nchunks
    arr_vdr = [0.0] * nchunks
    arr_ddr = [0.0] * nchunks
    arr_fw = [[0.0, 0.0, 0.0] for _ in range(nchunks)]
    for c in range(nchunks):
        for ev in by_chunk.get(c, ()):
            if ev["fresh"]:
                started = True
                seed_i = int(seed) + ev["i"]
                d = note_draws(seed_i)
                ev_draws[ev["i"]] = d
                fresh_chunk[ev["i"]] = c
                nrng_reset[c] = d["nrng"]
                crng = Lcg(d["crng"])          # (the post-draw state: the first chunk starts at draw 6)
                jit = wan = shim = vdr = ddr = 0.0
                fw = [0.0, 0.0, 0.0]
                if ev["kind"] == "fresh":
                    reset[c] = True
                else:
                    restrike[c] = True
        if started:
            active[c] = True
            jit += K_JIT * (crng.bip() - jit)
            wan += K_WAN * (crng.bip() - wan)
            shim += K_SHIM * (crng.bip() - shim)
            vdr += K_DRIFT * (crng.bip() - vdr)
            ddr += K_DRIFT * (crng.bip() - ddr)
            for k in range(3):
                fw[k] += K_FWAN * (crng.bip() - fw[k])
            arr_jit[c], arr_wan[c], arr_shim[c] = jit, wan, shim
            arr_vdr[c], arr_ddr[c] = vdr, ddr
            arr_fw[c] = list(fw)
    # --- pass 2: the chunk controls ---
    cents_arr = np.zeros(nchunks)
    f0_arr = np.zeros(nchunks)
    lf0_arr = np.zeros(nchunks)
    vdep_arr = np.zeros(nchunks)
    vph_arr = np.zeros(nchunks)
    swell_gain_arr = np.ones(nchunks)
    F_arr = np.zeros((3, nchunks))
    inc_arr = np.zeros(nchunks, np.int64)
    lvl_arr = np.zeros(nchunks, np.int64)
    sa_arr = np.zeros(nchunks, np.int64)
    sb_arr = np.zeros(nchunks, np.int64)
    xw_arr = np.zeros(nchunks, np.int64)
    gsrc_arr = np.zeros(nchunks)
    tc_arr = np.zeros(nchunks)
    c1_arr = np.zeros((3, nchunks))
    c2_arr = np.zeros((3, nchunks))
    g_arr = np.zeros((3, nchunks))
    air_arr = np.zeros(nchunks)
    burst_arr = np.zeros(nchunks)
    gate0_arr = np.zeros(nchunks)
    gated_arr = np.zeros(nchunks)
    fresh_idx_arr = np.full(nchunks, -1, np.int64)
    note_idx_arr = np.full(nchunks, -1, np.int64)

    e_glide = None
    pitch_cur = 0.0
    pitch_target = 0.0
    glide_k = 1.0
    cur_fresh = None
    cur_note = None
    vph = 0.0
    for c in range(nchunks):
        if not active[c]:
            continue
        t = c * DT
        for ev in by_chunk.get(c, ()):
            cur_note = ev["i"]
            if ev["fresh"]:
                cur_fresh = ev["i"]
                if ev["kind"] == "fresh":
                    e_glide = None                   # snap the glided knobs at a fresh voice; a re-strike keeps gliding
                pitch_cur = pitch_target = float(ev["midi"])
                glide_k = 1.0
                vph = ev_draws[ev["i"]]["vph"]
            else:
                pitch_target = float(ev["midi"])
                glide_k = trans_by_note[ev["i"]]["glide_k"]
        fresh_idx_arr[c] = cur_fresh
        note_idx_arr[c] = cur_note
        d = ev_draws[cur_fresh]
        fchunk = fresh_chunk[cur_fresh]
        tloc = (c - fchunk) * DT
        fseg = next(s for s in segs if s["fresh"] == cur_fresh)
        h = float(ka["human"][c]) / 64.0

        # the glided knobs (VOWEL, BODY, EFFORT, SOFT, CLOSE) and the stepped ones (VIBRATO, HUMAN, AIR)
        tv = float(ka["vowel"][c]) / 127.0
        tb = float(ka["body"][c]) / 127.0
        te = float(ka["effort"][c]) / 127.0
        targets = [tv, tb, te, float(ka["soft"][c]) / 127.0, float(ka["close"][c]) / 127.0]
        e_glide = targets if e_glide is None else [glide_to(a, b) for a, b in zip(e_glide, targets)]
        vibrato_norm = float(ka["vibrato"][c]) / 127.0
        air_norm = float(ka["air"][c]) / 127.0
        air_on = float(ka["air"][c]) > 0.0
        vel_now = float(notes[cur_note][3]) if cur_note is not None else 64.0

        # pitch: score's smoothstep glide (anticipating 30 ms) or causal's one-pole at the chunk rate
        if timing == "score":
            pitch_base = float(notes[fseg["fresh"]][2])
            pitch_semi = pitch_base
            for tr in fseg["trans"]:
                pitch_semi += float(gesture("glide", {"cents": (tr["midi"] - tr["prev_midi"]) * 100.0,
                                                       "dur": tr["gl"]}, t - (tr["t0"] - GLIDE_LEAD))) / 100.0
        else:
            pitch_cur += (pitch_target - pitch_cur) * glide_k
            pitch_semi = pitch_cur
        freq = 440.0 * (2.0 ** ((pitch_semi - 69.0) / 12.0))

        # vibrato depth: delay and fade-in from the fresh note, dips at legato changes, drifting depth
        vdep = float(gesture("vibrato", {"delay": d["vdl"], "fade": d["vfd"]}, tloc))
        for tr in fseg["trans"]:
            start = tr["t0"] - (0.0 if timing == "causal" else DIP_HALF)
            vdep *= float(gesture("vibrato_dip", {"half": DIP_HALF}, t - start))
        vph += 5.5 * (1.0 + G_VIB_RATE * arr_vdr[c]) * DT
        vph -= math.floor(vph)
        vib_amp = vibrato_norm * 63.5 * (1.0 + G_VIB_DEPTH * arr_ddr[c]) * vdep
        vib_cents = vib_amp * qm_sin_turns(vph)

        jit_c = G_JITTER * arr_jit[c]
        if jit_c > G_JIT_CLIP:
            jit_c = G_JIT_CLIP
        elif jit_c < -G_JIT_CLIP:
            jit_c = -G_JIT_CLIP
        scoop_c = float(gesture("scoop", {"depth": d["sc"], "dur": d["sd"]}, tloc))
        droop_start = fseg["end"] - (0.0 if timing == "causal" else DROOP_LEAD)
        droop_dur = DROOP_TIME if timing == "causal" else (fseg["rel"] + DROOP_LEAD)
        droop_c = float(gesture("droop", {"depth": 15.0, "dur": max(droop_dur, 1e-6)}, t - droop_start))
        cents = vib_cents + h * (jit_c + G_WANDER * arr_wan[c] + scoop_c + droop_c)

        lf0 = qm_log2(freq if freq > 20.0 else 20.0) + cents / 1200.0
        f0 = qm_exp2(lf0)
        if f0 > 8000.0:
            f0 = 8000.0
        inc = int(f0 * (4294967296.0 / SR))
        cents_arr[c] = 1200.0 * lf0 + MIDI_CENTS_OFFSET
        lf0_arr[c] = lf0
        f0_arr[c] = f0
        inc_arr[c] = inc
        vdep_arr[c] = vib_amp
        vph_arr[c] = vph

        # the swell (dB): score reads each long note's length over the spike's window [n0 - 0.05, n1 - 0.05);
        # causal rises fixed from the fresh note's start
        if swell:
            if timing == "score":
                db = 0.0
                for n in notes:
                    L = n[1] - n[0]
                    if L > 1.0 and n[0] - SWELL_EDGE <= t < n[1] - SWELL_EDGE:
                        db += float(gesture("swell", {"depth": 1.5, "rise": max(L, 0.2)}, t - n[0])) - 1.5
            else:
                db = float(gesture("swell", {"depth": 1.5, "rise": SWELL_RISE}, tloc)) - 1.5
            swell_gain = 10.0 ** (db / 20.0)
        else:
            swell_gain = 1.0
        swell_gain_arr[c] = swell_gain

        # source table levels
        octv = lf0 - VOX_LOG2_32
        if octv < 0.0:
            octv = 0.0
        lvl = int(math.floor(octv))
        x = octv - lvl
        if lvl >= nlevel - 1:
            lvl = nlevel - 2
            x = 1.0
        lvl_arr[c] = lvl
        sa_arr[c] = 32 - bits[lvl]
        sb_arr[c] = 32 - bits[lvl + 1]
        xw_arr[c] = int(x * 32768.0)

        # the source gain: low notes' lift, shimmer, the output gain, the swell
        gsrc = (gain * VOX_OUT * qm_exp2(0.35 * (VOX_LOG2_220 - lf0))
                * (1.0 + G_SHIMMER * h * arr_shim[c]) * swell_gain)
        gsrc_arr[c] = gsrc

        # the tilt: BODY's corner moved by EFFORT (+-1 octave); velocity adds VOX_VEL_EFFORT knob units
        eff = e_glide[2]
        if vel_effort:
            eff = eff + (VOX_VEL_EFFORT * (vel_now - 64.0) / 63.0) / 127.0
        fc = qm_exp2(VOX_LOG2_4500 + min(e_glide[1], 1.0) * VOX_LOG2_TILT_SPAN + 2.0 * (eff - 0.5)
                     - 2.25 * e_glide[3])
        if fc > 9000.0:
            fc = 9000.0
        tc = qm_coef(6.28318531 * fc / SR)
        tc_arr[c] = tc

        # the vowel: glided knob byte along u-o-a-e-i (0, 32, 64, 96, 127), morphed in log frequency
        vb = min(max(e_glide[0] * 127.0, 0.0), 127.0)
        if vb <= 32.0:
            vi, wv = 0, vb / 32.0
        elif vb <= 64.0:
            vi, wv = 1, (vb - 32.0) / 32.0
        elif vb <= 96.0:
            vi, wv = 2, (vb - 64.0) / 32.0
        else:
            vi, wv = 3, (vb - 96.0) / 31.0
        row0, row1 = VOWEL_TABLE[vi], VOWEL_TABLE[vi + 1]
        body_norm = e_glide[1]
        scale = 0.82 + 0.36 * body_norm
        sqs = qm_sqrt(scale)
        fl = [row0[k] + wv * (row1[k] - row0[k]) for k in range(3)]
        bw = [(row0[3 + k] + wv * (row1[3 + k] - row0[3 + k])) * sqs for k in range(3)]
        lv = [row0[6 + k] + wv * (row1[6 + k] - row0[6 + k]) for k in range(3)]
        small = float(smoothstep((body_norm - 1.0) * 2.54)) if body_norm > 1.0 else 0.0
        soft, close = e_glide[3], e_glide[4]
        # BODY past 127, a smaller singer; SOFT's wider formants; CLOSE toward closed lips
        fl[0] += 0.052 * small
        fl[2] += 0.058 * small
        lv[1] *= 1.0 + 0.95 * small
        lv[2] *= 1.0 + 3.5 * small
        bw[1] *= 1.0 - 0.36 * small
        bw[2] += 110.0 * small
        bw[0] *= 1.0 + 0.50 * soft
        bw[1] *= 1.0 + 0.35 * soft
        if close > 0.0:
            for k, (hz, w, g) in enumerate(((264.0, 80.0, 0.72), (1000.0, 220.0, 0.16), (2250.0, 280.0, 0.16))):
                fl[k] += close * (math.log2(hz) - fl[k])
                bw[k] += close * (w - bw[k])
                lv[k] *= (g / lv[k]) ** close
        if small > 0.0 and f0 > 530.0:
            lv[2] *= 1.0 - 0.64 * small * float(smoothstep((f0 - 530.0) / 300.0))
        fl = [fl[k] + G_FWANDER * h * arr_fw[c][k] for k in range(3)]
        bw = [bw[k] + 0.10 * f0 for k in range(3)]
        ff = [qm_exp2(fl[k]) * scale for k in range(3)]
        ff[0] = smooth_max(ff[0], 1.1 * f0)
        ff[1] = smooth_max(ff[1], 1.4 * ff[0])
        ff[2] = smooth_max(ff[2], ff[1] + 450.0)
        for k in range(3):
            fk = ff[k] if ff[k] < 9900.0 else 9900.0
            F_arr[k, c] = fk
            r = qm_decay(3.14159265 * bw[k] / SR)
            cs = qm_res_cos(fk / SR)
            c2t = 2.0 * cs * cs - 1.0
            c1_arr[k, c] = 2.0 * r * cs
            c2_arr[k, c] = -r * r
            g_arr[k, c] = (-1.0 if k == 1 else 1.0) * lv[k] * (1.0 - r) * qm_sqrt(1.0 - 2.0 * r * c2t + r * r)

        # the breath's chunk controls (its gain uses the tracker in the render loop)
        air_arr[c] = air_norm if air_on else 0.0
        burst_arr[c] = min(tloc / 0.012, 1.0) * qm_decay(tloc / 0.075) if tloc >= 0.0 else 0.0
        dd = 0.6 * min(max((500.0 - f0) / 250.0, 0.0), 1.0)
        gate0_arr[c] = 1.0 - dd
        gated_arr[c] = dd

    return dict(notes=notes, events=events, nframes=nframes, nchunks=nchunks, active=active, reset=reset,
                restrike=restrike, nrng_reset=nrng_reset,
                cents=cents_arr, f0=f0_arr, lf0=lf0_arr, vib_depth=vdep_arr, vib_phase=vph_arr,
                swell_gain=swell_gain_arr, F=F_arr, inc=inc_arr, lvl=lvl_arr, sa=sa_arr, sb=sb_arr,
                xw=xw_arr, gsrc=gsrc_arr, tc=tc_arr, c1=c1_arr, c2=c2_arr, g=g_arr, air=air_arr,
                burst=burst_arr, gate0=gate0_arr, gated=gated_arr)


# ------------------------------------------------------------------ the steady note's alias line, the table search ---
ALIAS_BUDGET = 73696 - 50804 - 16 * 1024     # the table's flash budget in run B (about 6.5 KB, plan Task 2)


def alias_line(y, midi):
    """the VOX spike's alias measure of a steady held note's 44,100 Hz render: the strongest non-harmonic line under
    11 kHz (in 40 Hz .. 11,000 Hz, away from every k f0 by more than 15 Hz) against the strongest harmonic peak
    (within +-8 Hz of k f0, k f0 < 11,025 - 30), in dBc, with the line's frequency in Hz"""
    f0 = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    y = np.asarray(y, dtype=np.float64)
    if not np.isfinite(y).all():
        raise ValueError("alias_line: non-finite input")
    a, b = int(ALIAS_T0 * ALIAS_SR), int((ALIAS_T0 + ALIAS_SECS) * ALIAS_SR)
    x = y[a:b]
    n = len(x)
    w = np.blackman(n)
    X = np.abs(np.fft.rfft(x * w)) / (w.sum() / 2.0)
    db = 20.0 * np.log10(X + 1e-12)
    fr = np.fft.rfftfreq(n, 1.0 / ALIAS_SR)
    ks = [k for k in range(1, 400) if k * f0 < 11025.0 - 30.0]
    top = max(float(db[np.searchsorted(fr, k * f0 - 8.0, "right"):
                           np.searchsorted(fr, k * f0 + 8.0, "left")].max()) for k in ks)
    if not (np.isfinite(X).all() and math.isfinite(top)):
        raise ValueError("alias_line: non-finite spectrum")
    valid = (fr > 40.0) & (fr < 11000.0)
    for k in range(1, 400):
        fk = k * f0
        if fk - 15.0 >= 11000.0:
            break
        valid[np.searchsorted(fr, fk - 15.0, "left"):np.searchsorted(fr, fk + 15.0, "right")] = False
    j = int(np.argmax(np.where(valid, db, -400.0)))
    dbc, hz = float(db[j] - top), float(fr[j])
    if not (math.isfinite(dbc) and math.isfinite(hz)):
        raise ValueError("alias_line: non-finite measurement")
    return dbc, hz


def steady_render(midi, seed=12345, secs=4.0, table=None):
    """the held 'a' the alias search measures: VIBRATO and HUMAN 0, the causal timing's steady voice (swell and
    velocity's EFFORT lift off), four seconds at 44,100 Hz; table as render's"""
    kn = dict(vowel=64.0, body=64.0, effort=64.0, vibrato=0.0, air=0.0, human=0.0)
    return render([(0.0, secs, midi, 100, "fresh")], kn, secs, seed=seed, timing="causal", swell=False,
                  vel_effort=False, table=table)


# ------------------------------------------------------------------ the table's alias search (Task 2) ---
@lru_cache(maxsize=None)
def _steady_controls(midi):
    """the steady held 'a' note's controls at chunk 0 from the twin's own _compute; in a steady note they do not move
    (VIBRATO and HUMAN 0, a fresh note, swell and velocity's lift off): inc, lf0, lvl, xw, tc and the resonators"""
    kn = dict(vowel=64.0, body=64.0, effort=64.0, vibrato=0.0, air=0.0, human=0.0)
    c = _compute([(0.0, CHUNK / OUT_SR, midi, 100, "fresh")], kn, CHUNK / OUT_SR, 12345, "causal", False, False, None)
    return dict(inc=int(c["inc"][0]), lvl=int(c["lvl"][0]), xw=int(c["xw"][0]), lf0=float(c["lf0"][0]),
                tc=float(c["tc"][0]), c1=c["c1"][:, 0].copy(), c2=c["c2"][:, 0].copy(), g=c["g"][:, 0].copy())


def _alias_frames():
    """the output frames the alias window needs: 44,100 Hz up to the window's end (ALIAS_T0 + ALIAS_SECS)"""
    n_out = int(round((ALIAS_T0 + ALIAS_SECS) * ALIAS_SR))
    if n_out % 2:
        raise ValueError("vox_twin: the alias window must end on an even frame")
    return n_out


@lru_cache(maxsize=None)
def _steady_phase(midi):
    """the phase accumulator of every half-rate sample of a steady note up to the alias window's end"""
    inc = _steady_controls(midi)["inc"]
    return (np.arange(_alias_frames() // 2, dtype=np.int64) * inc) & 0xFFFFFFFF


def _read_seq(block, bits, ph, read):
    """the vectorized read_level over an int64 phase array: a level's guarded numpy block, its length's log2"""
    sa = 32 - bits
    ia = ph >> sa
    frac = (ph >> (sa - 15)) & 0x7FFF
    return _read_guarded(block, ia, frac, read)


def _guarded_np(lv, read):
    """one Q15 level as a numpy int64 guarded block (sample ia at block[ia + 1], as _blocks)"""
    tail = [lv[0], lv[1]] if read == "cubic" else [lv[0]]
    return np.asarray([lv[-1]] + lv + tail, dtype=np.int64)


def _steady_alias_from_reads(va, vb, midi, gain):
    """the steady note's alias_line from the two levels' already-read Q15 sequences: the C's integer crossfade, the
    tilt and the three resonators (scipy's lfilter), the linear half-sample x2 and the VOX spike's measure"""
    import scipy.signal as sig
    ctl = _steady_controls(midi)
    v = va + (((vb - va) * ctl["xw"]) >> 15)
    xs = v.astype(np.float64) * (gain * VOX_OUT * qm_exp2(0.35 * (VOX_LOG2_220 - ctl["lf0"])))
    tc = ctl["tc"]
    tz = sig.lfilter([tc], [1.0, -(1.0 - tc)], xs)
    y = sig.lfilter([float(ctl["g"][0])], [1.0, -float(ctl["c1"][0]), -float(ctl["c2"][0])], tz)
    for k in (1, 2):
        y = y + sig.lfilter([float(ctl["g"][k])], [1.0, -float(ctl["c1"][k]), -float(ctl["c2"][k])], tz)
    out = np.empty(2 * len(y), dtype=np.float64)
    out[0::2] = 0.5 * (np.concatenate(([0.0], y[:-1])) + y)
    out[1::2] = y
    return alias_line(out.astype(np.float32), midi)


def _alias_choices():
    """the ten choices a level (length multiplier, ceiling fraction) and the candidate Q15 tables at one fixed Q:
    the step 1 table's, reduced if the loudest candidate would overflow int16 (level 0 doubled at ceiling 7/8
    grounds to 32,801, 34 over, at the step 1 Q, so the fixed Q is 9,128.01; the gain is 1/Q)"""
    c = gen_vox.harmonics(max(len(gen_vox.held(f0, gen_vox.BASE_N[i] * m))
                              for i, f0 in enumerate(gen_vox.F0) for m in gen_vox.LEN_MULT))
    peak = 0.0
    cont = {}
    for i, f0 in enumerate(gen_vox.F0):
        for m in gen_vox.LEN_MULT:
            for fr in gen_vox.CEIL_FRACS:
                n = gen_vox.BASE_N[i] * m
                kmax = len(gen_vox.ceiling_ks(f0, n, fr))
                tab = gen_vox.level(c, f0, n, kmax)
                cont[(i, m, fr)] = tab
                peak = max(peak, max(abs(v) for v in tab))
    q = min(gen_vox.base_q(), 32767.0 / peak)
    out = []
    for i, f0 in enumerate(gen_vox.F0):
        row = []
        for m in gen_vox.LEN_MULT:
            for fr in gen_vox.CEIL_FRACS:
                n = gen_vox.BASE_N[i] * m
                kmax = len(gen_vox.ceiling_ks(f0, n, fr))
                row.append(dict(mult=m, frac=fr, n=n, kmax=kmax, bits=int(math.log2(n)),
                                raw=[int(round(v * q)) for v in cont[(i, m, fr)]]))
        out.append(row)
    return out, q


def _dp_path(pair_pass, choices):
    """the chain's smallest passing set of one choice a level: minimise the total length (bytes), then the
    harmonics cut (prefer more kept), over the seven levels with every adjacent pair passing"""
    nlev = len(choices)
    nch = len(choices[0])
    inf = (10 ** 12, 10 ** 12)
    cost = [[inf] * nch for _ in range(nlev)]
    prev = [[None] * nch for _ in range(nlev)]
    for ci in range(nch):
        c = choices[0][ci]
        cost[0][ci] = (c["n"], -c["kmax"])
    for i in range(nlev - 1):
        for ci in range(nch):
            add = (choices[i + 1][ci]["n"], -choices[i + 1][ci]["kmax"])
            for pi in range(nch):
                if pair_pass[i][pi][ci] and cost[i][pi] != inf:
                    cand = (cost[i][pi][0] + add[0], cost[i][pi][1] + add[1])
                    if cand < cost[i + 1][ci]:
                        cost[i + 1][ci] = cand
                        prev[i + 1][ci] = pi
    best = min(range(nch), key=lambda ci: cost[nlev - 1][ci])
    if cost[nlev - 1][best] == inf:
        return None
    path = [best]
    for i in range(nlev - 1, 0, -1):
        path.append(prev[i][path[-1]])
    return list(reversed(path))


def alias_search(reads=("linear", "cubic"), notes=None, log=None):
    """Task 2's alias search: for each read, over every pair of adjacent levels (i, i + 1) and its 10 x 10 choices,
    render the notes reading that pair on the steady held 'a' and cache the worst line; the chain's DP then gives
    the smallest passing set within the table's flash budget. One Q15 scale holds for every candidate (gen_vox's
    step 1 Q, reduced only if the loudest candidate would overflow int16). Returns {read: dict}."""
    notes = list(ALIAS_MIDI if notes is None else notes)
    say = log or (lambda *a: None)
    choices, q = _alias_choices()
    say(f"alias: fixed Q {q:g} (gain {1.0 / q:.9e}), budget {ALIAS_BUDGET} B, {len(choices[0])} choices a level")
    ctl_midi = {m: _steady_controls(m) for m in notes}
    pairs = {m: ctl_midi[m]["lvl"] for m in notes}
    res = {}
    for read in reads:
        guards = gen_vox.GUARDS[read]
        blocks = [[_guarded_np(ch["raw"], read) for ch in row] for row in choices]
        pass_pair, note_line = [], {}
        for i in range(len(choices) - 1):
            pair_notes = [m for m in notes if pairs[m] == i]
            wmost = np.full((10, 10), -400.0)
            for m in pair_notes:
                ph = _steady_phase(m)
                vas = [_read_seq(blocks[i][ci], choices[i][ci]["bits"], ph, read) for ci in range(10)]
                vbs = [_read_seq(blocks[i + 1][ci], choices[i + 1][ci]["bits"], ph, read) for ci in range(10)]
                lines = [[None] * 10 for _ in range(10)]
                for ca in range(10):
                    for cb in range(10):
                        dbc, hz = _steady_alias_from_reads(vas[ca], vbs[cb], m, 1.0 / q)
                        lines[ca][cb] = (dbc, hz)
                        if dbc > wmost[ca, cb]:
                            wmost[ca, cb] = dbc
                note_line[m] = lines
            pass_pair.append((wmost <= ALIAS_GATE_DBC).tolist())
            say(f"  {read} pair {i}-{i + 1} ({len(pair_notes)} notes): best {float(wmost.min())!r} dBc, "
                f"worst {float(wmost.max())!r} dBc, {int((wmost <= ALIAS_GATE_DBC).sum())}/100 pass")
        path = _dp_path(pass_pair, choices)
        out = dict(read=read, path=path, q=q, guards=guards)
        if path is None:
            say(f"alias {read}: no passing set at all")
            res[read] = out
            continue
        nsum = sum(choices[i][path[i]]["n"] for i in range(len(choices)))
        nbytes = 2 * (nsum + len(choices) * guards)
        lines = [note_line[m][path[pairs[m]]][path[pairs[m] + 1]] for m in notes]
        fails = [(m, lines[j][0], lines[j][1]) for j, m in enumerate(notes) if lines[j][0] > ALIAS_GATE_DBC]
        wj = max(range(len(notes)), key=lambda j: lines[j][0])
        out.update(bytes=nbytes, nsum=nsum, levels=[dict(n=choices[i][path[i]]["n"], kmax=choices[i][path[i]]["kmax"],
                                                             mult=choices[i][path[i]]["mult"], frac=choices[i][path[i]]["frac"])
                                                    for i in range(len(choices))],
                   worst=lines[wj][0], worst_midi=notes[wj], worst_hz=lines[wj][1], fails=len(fails),
                   within=nbytes <= ALIAS_BUDGET)
        say(f"alias {read}: {nbytes} B (levels {[lv['n'] for lv in out['levels']]}, ceilings "
            f"{[lv['kmax'] for lv in out['levels']]}), worst {out['worst']!r} dBc at MIDI {out['worst_midi']} "
            f"({out['worst_hz']!r} Hz), {out['fails']} failing notes, "
            f"{'within' if out['within'] else 'over'} the {ALIAS_BUDGET} B budget")
        res[read] = out
    return res


def alias_confirm(read=None, lens=None, ceils=None, midi_range=None, log=None):
    """the full sweep, MIDI 33-84, of a candidate table (read, lengths, ceilings; default: gen_vox's chosen table)
    at its production Q15 scale through render: the alias search's winner confirmed before it counts; returns
    (failing notes, worst dBc, worst midi, worst Hz)"""
    say = log or (lambda *a: None)
    if read is None:
        read = gen_vox.READ
    if lens is None:
        lens = tuple(n for _, n in gen_vox.LEVELS)
    if ceils is None:
        ceils = tuple(gen_vox.CEILINGS)
    lens, ceils = tuple(lens), tuple(ceils)
    spec = (read, lens, ceils)
    _table(*spec)                         # validates the read and builds the production table once
    midis = list(ALIAS_MIDI if midi_range is None else midi_range)
    bad, worst = [], None
    for m in midis:
        dbc, hz = alias_line(steady_render(m, table=spec), m)
        if dbc > ALIAS_GATE_DBC:
            bad.append((m, dbc, hz))
        if worst is None or dbc > worst[0]:
            worst = (dbc, m, hz)
    nbytes = 2 * (sum(lens) + len(lens) * gen_vox.GUARDS[read])
    say(f"alias confirm ({read}, levels {list(lens)}, ceilings {list(ceils)}, {nbytes} B): {len(bad)} failing "
        f"notes; worst {worst[0]!r} dBc at MIDI {worst[1]} ({worst[2]!r} Hz)")
    return bad, worst[0], worst[1], worst[2]


def _main(argv):
    if "--alias" not in argv:
        raise SystemExit("usage: tools/vox_twin.py --alias [--read linear|cubic]")
    read = None
    if "--read" in argv:
        read = argv[argv.index("--read") + 1] if argv.index("--read") + 1 < len(argv) else ""
        if read not in ("linear", "cubic"):
            raise SystemExit("vox_twin: --read linear|cubic")
    reads = (read,) if read else ("linear", "cubic")
    res = alias_search(reads, log=print)
    cands = [r for r in res.values() if r.get("path") is not None and r["within"]]
    if not cands:
        print("no candidate within the budget passes -60 dBc at every note (Task 2's fallback)")
        return 0
    win = min(cands, key=lambda r: (r["bytes"], 0 if r["read"] == "linear" else 1))
    lens = tuple(lv["n"] for lv in win["levels"])
    ceils = tuple(lv["kmax"] for lv in win["levels"])
    bad, worst_dbc, worst_midi, worst_hz = alias_confirm(win["read"], lens, ceils, log=print)
    if bad:
        print(f"rejected: {win['read']}, {win['bytes']} B (levels {list(lens)}, ceilings {list(ceils)}) failed the "
              f"full sweep: {len(bad)} failing notes; worst {worst_dbc!r} dBc at MIDI {worst_midi} "
              f"({worst_hz!r} Hz)")
        return 1
    print(f"winner: {win['read']}, {win['bytes']} B, worst {worst_dbc!r} dBc at MIDI {worst_midi} "
          f"({worst_hz!r} Hz), 0 failing notes over {len(ALIAS_MIDI)}; levels/ceilings "
          + ", ".join(f"{lv['n']}/{lv['kmax']}" for lv in win["levels"]))
    return 0


# ------------------------------------------------------------------ the audio ---
def render(notes, knobs, secs, seed, timing="score", swell=True, vel_effort=True, porta=None, table=None):
    """a voice render at 44,100 Hz, float32 mono: the twin's whole chain from notes and knobs; porta is the causal
    caller's legato portamento (None/0 immediate, seconds or per-transition durations, "drawn" the spike-style draw);
    table is None for gen_vox's chosen table, or a candidate (read, lengths, ceilings) at its production Q15 scale"""
    ctrl = _compute(notes, knobs, secs, seed, timing, swell, vel_effort, porta, table=table)
    nframes = ctrl["nframes"]
    if nframes <= 0:
        return np.zeros(0, dtype=np.float32)
    nchunks = ctrl["nchunks"]
    levels, bits, gain, flow, read = _table(*(table or ()))
    flow = list(flow)
    out = np.zeros(ctrl["nframes"], dtype=np.float64)
    line = np.zeros(CHUNK, dtype=np.float64)

    active = ctrl["active"]
    reset = ctrl["reset"]
    restrike = ctrl["restrike"]
    gsrc_a = ctrl["gsrc"]
    tc_a = ctrl["tc"]
    c1_a, c2_a, g_a = ctrl["c1"], ctrl["c2"], ctrl["g"]
    inc_a, lvl_a, sa_a, sb_a, xw_a = ctrl["inc"], ctrl["lvl"], ctrl["sa"], ctrl["sb"], ctrl["xw"]
    air_a, burst_a, gate0_a, gated_a = ctrl["air"], ctrl["burst"], ctrl["gate0"], ctrl["gated"]

    ph = 0
    tz = 0.0
    p0 = p1 = p2 = 0.0
    q0 = q1 = q2 = 0.0
    nrng = 0
    hx = hy = l1 = l2 = 0.0
    trk = 0.0
    prev_ms = 0.0
    have_prev = False
    half = 0
    last = 0.0
    buf = [0.0] * (CHUNK // 2 + 1)
    for c in range(nchunks):
        base = c * CHUNK
        if base >= nframes:
            break
        if reset[c]:
            ph = 0
            tz = 0.0
            p0 = p1 = p2 = q0 = q1 = q2 = 0.0
            hx = hy = l1 = l2 = 0.0
            trk = 0.0
            prev_ms = 0.0
            have_prev = False
            half = 0
            last = 0.0
        if reset[c] or restrike[c]:
            nrng = int(ctrl["nrng_reset"][c])
        if not active[c]:
            continue
        if have_prev:
            trk += K_TRACK * (prev_ms - trk)
        m = min(CHUNK, nframes - base)
        n = (m - half + 1) >> 1
        lvl = int(lvl_a[c])
        ta = levels[lvl]
        tb = levels[lvl + 1]
        sa = int(sa_a[c])
        sb = int(sb_a[c])
        fa = sa - 15
        fb = sb - 15
        xw = int(xw_a[c])
        inc = int(inc_a[c])
        gs = float(gsrc_a[c])
        tc = float(tc_a[c])
        g0, g1, g2 = float(g_a[0, c]), float(g_a[1, c]), float(g_a[2, c])
        a0, a1, a2 = float(c1_a[0, c]), float(c1_a[1, c]), float(c1_a[2, c])
        b0, b1, b2 = float(c2_a[0, c]), float(c2_a[1, c]), float(c2_a[2, c])
        air_norm = float(air_a[c])
        air_on = air_norm > 0.0
        if air_on:
            bg = 8.0 * air_norm * (0.077 * qm_sqrt(max(trk, 0.0)) + 0.02 * float(burst_a[c]))
        else:
            bg = 0.0
        gt0 = float(gate0_a[c])
        gtd = float(gated_a[c])
        acc = 0.0
        for i in range(n):
            ia = ph >> sa
            ib = ph >> sb
            va = read_level(ta, ia, (ph >> fa) & 0x7FFF, read)
            vb = read_level(tb, ib, (ph >> fb) & 0x7FFF, read)
            tz += tc * (float(va + (((vb - va) * xw) >> 15)) * gs - tz)
            x = tz
            if air_on:
                nrng = (nrng * 1664525 + 1013904223) & 0xFFFFFFFF
                sn = nrng - (1 << 32) if nrng >= (1 << 31) else nrng
                nz = sn * (1.0 / 2147483648.0)
                hy = HP_A * (hy + nz - hx)
                hx = nz
                l = LP_G * hy + LP_K1 * l1 + LP_K2 * l2
                l2 = l1
                l1 = l
                x += l * bg * (gt0 + gtd * flow[ph >> 26])
            y0 = g0 * x + a0 * p0 + b0 * q0
            y1 = g1 * x + a1 * p1 + b1 * q1
            y2 = g2 * x + a2 * p2 + b2 * q2
            q0, q1, q2 = p0, p1, p2
            p0, p1, p2 = y0, y1, y2
            xout = y0 + y1 + y2
            acc += xout * xout
            buf[i] = xout
            ph = (ph + inc) & 0xFFFFFFFF
        if n > 0:
            prev_ms = acc / n
            have_prev = True
        # the linear half-sample x2 (the hybrid's convention; an odd end owes the frame)
        j = 0
        k = 0
        a = last
        if half:
            line[j] = a
            j += 1
        while j + 2 <= m:
            b = buf[k]
            k += 1
            line[j] = 0.5 * (a + b)
            line[j + 1] = b
            a = b
            j += 2
        if j < m:
            b = buf[k]
            line[j] = 0.5 * (a + b)
            a = b
            half = 1
        else:
            half = 0
        last = a
        out[base:base + m] = line[:m]
    if timing == "score":
        out *= envelope(ctrl["notes"], secs)
    return out.astype(np.float32)


def chunk_trace(notes, knobs, secs, seed, timing="score", swell=True, vel_effort=True, porta=None):
    """the chunk controls: t, cents (total pitch), vib_depth (cents peak), vib_phase (turns), swell_gain (linear),
    F1..F3 (Hz after the rules), f0 (Hz); porta as render's"""
    ctrl = _compute(notes, knobs, secs, seed, timing, swell, vel_effort, porta)
    nch = ctrl["nchunks"]
    return dict(t=np.arange(nch) * DT, cents=ctrl["cents"], vib_depth=ctrl["vib_depth"],
                vib_phase=ctrl["vib_phase"], swell_gain=ctrl["swell_gain"],
                F1=ctrl["F"][0].copy(), F2=ctrl["F"][1].copy(), F3=ctrl["F"][2].copy(), f0=ctrl["f0"].copy())


if __name__ == "__main__":
    sys.exit(_main(sys.argv[1:]))
