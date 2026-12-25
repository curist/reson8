#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The hybrid engine's calibration tool (tools/hybrid_cal.py) and the set it committed (tools/hybrid/piano.rec,
piano.atk; design: docs/superpowers/specs/2026-11-12-hybrid-engine-design.md §5, §6): the record's round trip and its
CRC, the ranges serialize refuses, the committed set's zones, its partials' frequencies against the analysis
(tests/fixtures/hybrid_ref.json), the attacks through their checkpoints, the size, the header tools/gen_hybrid.py
makes of it, and (with the VCSL recordings in build/hybrid-spike/src4, git-ignored, or wherever HYBRID_SRC points) each
attack against the spike's own device path and the whole set rebuilt through tools/instruments.py's spec, byte for byte —
the refactor that gave the tool a set spec cannot move grand's sound. The region's sets (tools/hybrid/<name>/, guitar
and bass) have its own case, every claim from their rows in tools/instruments.py.
  uv run --with numpy python tests/host/hybrid_cal_test.py      (tests/run_tests.sh runs it)"""
import copy
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import instruments as bs  # noqa: E402
import hybrid_cal as hc  # noqa: E402
import sampleio as sio  # noqa: E402

REC = (ROOT / "tools/hybrid/piano.rec").read_bytes() if (ROOT / "tools/hybrid/piano.rec").exists() else b""
ATK = (ROOT / "tools/hybrid/piano.atk").read_bytes() if (ROOT / "tools/hybrid/piano.atk").exists() else b""
REF = json.loads((ROOT / "tests/fixtures/hybrid_ref.json").read_text())
SRC = Path(os.environ.get("HYBRID_SRC", ROOT / "build/hybrid-spike/src4"))
ROOTS = bs.get("piano")["roots"]
SET_FILES = {}


def set_files(name):
    """a region set's committed bytes and its fixture (tools/hybrid/<name>/, tests/fixtures/<name>_ref.json)"""
    if name not in SET_FILES:
        d = ROOT / "tools/hybrid" / name
        SET_FILES[name] = ((d / f"{name}.rec").read_bytes(), (d / f"{name}.atk").read_bytes(),
                           json.loads((ROOT / "tests/fixtures" / bs.get(name)["ref"]).read_text()))
    return SET_FILES[name]

bad = 0


def check(what, ok):
    global bad
    print(f"{what:<96} {'ok' if ok else 'FAIL'}")
    bad += not ok


def two_zones():
    """a hand-built set: every field away from its default, a zone with beats and one without"""
    p = lambda n, lv: {"n": n, "level": lv, "phase": 200, "dev": -46, "rates": [-20, 64, 127], "t1": 17, "t2": 73}
    return {"minor": 0, "family": 1, "identity": 1, "req": 0, "opt": 0, "rate": 22050, "peak": 30000, "xfade": 1,
            "zones": [{"lo": 21, "hi": 40, "vlo": 0, "vhi": 127, "root": 27, "fine": -227, "gain": 0, "off": 0,
                       "n": 2759, "tx": 1323, "L": 1436, "b7": 2015, "resid": -12,
                       "partials": [p(3, 40), p(6, 47), p(2, 120)],
                       "beats": [{"rate": 50, "depth": 255}, {"rate": 0, "depth": 0}]},
                      {"lo": 41, "hi": 108, "vlo": 0, "vhi": 127, "root": 60, "fine": -64, "gain": -150, "off": 2816,
                       "n": 1764, "tx": 1323, "L": 441, "b7": 3165, "resid": -16, "partials": [p(1, 30)],
                       "beats": []}]}


def test_round_trip():
    z = two_zones()
    rec = hc.serialize(z)
    check("round trip: parse(serialize(z)) == z, a two-zone set", hc.parse(rec) == z)
    check("the header: HYB1, 32 / 28 / 10 / 2 B strides, its length", rec[:4] == b"HYB1" and
          tuple(rec[9:12]) == (32, 28, 10) and rec[21] == 2 and struct.unpack_from("<I", rec, 24)[0] == len(rec) ==
          32 + 2 * 28 + 4 * 10 + 2 * 2)
    crc = struct.unpack_from("<I", rec, 28)[0]
    same = []
    for i in range(len(rec)):
        if 28 <= i < 32:
            continue
        b = bytearray(rec)
        b[i] ^= 0x5A
        if hc.crc_of(bytes(b)) == crc:
            same.append(i)
    check("the CRC changes when any byte does", not same)
    b = bytearray(rec)
    b[40] ^= 1
    try:
        hc.parse(bytes(b))
        check("a flipped byte is refused by parse", False)
    except ValueError:
        check("a flipped byte is refused by parse", True)


def test_serialize_raises():
    def refused(what, edit):
        z = two_zones()
        edit(z)
        try:
            hc.serialize(z)
            check(f"serialize refuses {what}", False)
        except ValueError:
            check(f"serialize refuses {what}", True)
    refused("a deviation of 128 cents", lambda z: z["zones"][0]["partials"][0].update(dev=128))
    refused("a rate code of -128", lambda z: z["zones"][0]["partials"][1].update(rates=[-128, 0, 0]))
    refused("t1 >= t2", lambda z: z["zones"][0]["partials"][0].update(t1=73))
    refused("t2 at 2.55 s", lambda z: z["zones"][0]["partials"][0].update(t2=255))
    refused("partial n 0", lambda z: z["zones"][0]["partials"][0].update(n=0))
    refused("level 256", lambda z: z["zones"][0]["partials"][0].update(level=256))
    refused("B x 1e7 of 65,536", lambda z: z["zones"][0].update(b7=65536))
    refused("t_x + L != the attack's samples", lambda z: z["zones"][0].update(tx=1324))
    refused("an attack offset off a 128-sample block", lambda z: z["zones"][1].update(off=2800))
    refused("25 partials", lambda z: z["zones"][1].update(partials=z["zones"][1]["partials"] * 25))
    refused("7 beats", lambda z: z["zones"][0].update(partials=z["zones"][0]["partials"] * 3,
                                                       beats=z["zones"][0]["beats"] * 4))
    refused("more beats than partials", lambda z: z["zones"][1].update(beats=[{"rate": 1, "depth": 1}] * 2))
    refused("an attack of 8,193 samples", lambda z: z["zones"][1].update(n=8193, tx=7752))
    refused("33 zones", lambda z: z.update(zones=[copy.deepcopy(z["zones"][1]) for _ in range(33)]))


def test_rate_code_sat():
    """a keyed partial past the rate byte (245 dB/s, a pluck's fastest) is held at it and says so; in range, it is
    rate_code's own (the committed sets were built in range, so their bytes cannot move)"""
    check("rate_code_sat: a decay past the byte holds at 127, flagged",
          hc.rate_code_sat(hc.rate_dbs(127) * 1.05) == (127, True))
    check("rate_code_sat: a rise past the byte holds at -127, flagged",
          hc.rate_code_sat(-hc.rate_dbs(127) * 1.05) == (-127, True))
    check("rate_code_sat: in range, rate_code's code, unflagged",
          all(hc.rate_code_sat(hc.rate_dbs(v)) == (hc.rate_code(hc.rate_dbs(v)), False)
              for v in (-127, -40, 0, 64, 127)))


HELD = {"vib_rate": 110, "vib_depth": 60, "onset": 30, "full": 80, "slow_c": 40, "slow_db": 25, "bright": 20}


def held_set():
    """a two-zone held set: every zone field at a mid value, partials' flick in -127..127, last rates 0, no beats"""
    s = two_zones()
    s.update(minor=1, family=2, identity=4)
    for z in s["zones"]:
        z["beats"] = []
        z.update(HELD)
        for j, p in enumerate(z["partials"]):
            p["rates"] = [-20, 64, 0]
            p["flick"] = (-127, 0, 127)[j % 3]
    s["zones"][1]["partials"][0]["flick"] = -53
    return s


def test_held_round_trip():
    s = held_set()
    rec = hc.serialize(s)
    check("held round trip: parse(serialize(s)) == s, a two-zone held set", hc.parse(rec) == s)
    check("the held header: minor 1, family 2, zone stride 36, its length",
          rec[4] == 1 and rec[5] == 2 and tuple(rec[9:12]) == (32, 36, 10) and
          struct.unpack_from("<I", rec, 24)[0] == len(rec) == 32 + 2 * 36 + 4 * 10)
    z0 = rec[32:32 + 36]
    check("a zone's last eight bytes: rate, depth, onset, full, slow_c, slow_db, bright, 0",
          list(z0[28:]) == [110, 60, 30, 80, 40, 25, 20, 0])
    check("a partial's byte 9 is its flick as an i8", rec[32 + 36 + 9] == 129 and rec[32 + 36 + 10 + 9] == 0)
    k = hc.serialize(two_zones())
    check("a keyed record stays minor 0, family 1, zone stride 28", k[4] == 0 and k[5] == 1 and k[10] == 28)


def test_held_check_raises():
    def refused(what, edit, mk=held_set):
        s = mk()
        edit(s)
        try:
            hc.serialize(s)
            check(f"serialize refuses {what}", False)
        except ValueError:
            check(f"serialize refuses {what}", True)
    refused("a held zone with beats", lambda s: s["zones"][0].update(beats=[{"rate": 1, "depth": 1}]))
    refused("a held partial's last rate other than 0", lambda s: s["zones"][0]["partials"][0].update(rates=[1, 2, 1]))
    refused("full < onset", lambda s: s["zones"][0].update(onset=81))
    refused("a field of 256", lambda s: s["zones"][0].update(vib_depth=256))
    refused("a field of -1", lambda s: s["zones"][1].update(bright=-1))
    refused("a missing zone field", lambda s: s["zones"][0].pop("slow_db"))
    refused("a missing flick", lambda s: s["zones"][0]["partials"][0].pop("flick"))
    refused("a flick of 128", lambda s: s["zones"][0]["partials"][0].update(flick=128))
    refused("a flick of -128", lambda s: s["zones"][0]["partials"][0].update(flick=-128))
    refused("a keyed zone carrying a held field", lambda s: s["zones"][0].update(onset=3), two_zones)
    refused("a keyed partial carrying a flick", lambda s: s["zones"][0]["partials"][0].update(flick=3), two_zones)
    rec = bytearray(hc.serialize(held_set()))
    rec[4] = 0
    rec[28:32] = struct.pack("<I", hc.crc_of(bytes(rec)))
    try:
        hc.parse(bytes(rec))
        check("parse refuses a held record of minor 0", False)
    except ValueError:
        check("parse refuses a held record of minor 0", True)


def test_held_render():
    """render_record on a held set (tests/host/held_fixture.py's voice set, root 60): motion 0 is straight (the breath's
    drift alone, slow_c 2 cents), motion 64 has the record's vibrato (tools/hybrid_held.motion's corrected depth within
    15 % of the 20 cents stored); the cap is one width now (both families play 12, hybrid.h HYB_KMAX)"""
    sys.path.insert(0, str(ROOT / "tests/host"))
    import held_fixture as hf
    import hybrid_held as hh
    s, atk = hf.voice_set()
    rec = hc.serialize(s)
    depth = s["zones"][0]["vib_depth"] * 0.25
    for m in (0, 64):
        y = hc.render_record(rec, atk, 60, 100, 3.0, {"motion": m})[::2]
        tr = hh.track(y, 60)
        w0, w1 = tr["w"]
        cents = 1200 * np.log2(tr["fin"][int(w0 * hh.SR):int(w1 * hh.SR)] / tr["f0"])
        if m == 0:
            check(f"held render, motion 0: the pitch's std {cents.std():.2f} cents (< 2: no vibrato, slow_c 2)",
                  cents.std() < 2.0)
        else:
            got = hh.motion(tr)["depth"]
            check(f"held render, motion 64: the measured depth {got:.1f} cents, the record's {depth:.0f} (within 15 %)",
                  abs(got / depth - 1) <= 0.15)
    check("the cap is one width: the keyed family 12, the held family 12",
          hc.kmax(hc.FAM_KEYS) == 12 == hc.kmax(hc.FAM_HELD))


def test_committed_set():
    s = hc.parse(REC)
    zs = s["zones"]
    check("piano.rec parses: 8 zones, family keys, identity piano, minor 0",
          len(zs) == 8 and s["family"] == 1 and s["identity"] == 1 and s["minor"] == 0)
    check(f"roots {ROOTS}", [z["root"] for z in zs] == ROOTS)
    cover = [0] * 128
    for z in zs:
        for m in range(z["lo"], z["hi"] + 1):
            cover[m] += 1
    check("the zones cover 21-108 once, nothing outside", cover[21:109] == [1] * 88 and sum(cover) == 88)
    halves = all(zs[i]["hi"] == (zs[i]["root"] + zs[i + 1]["root"]) // 2 and zs[i + 1]["lo"] == zs[i]["hi"] + 1
                 for i in range(7))
    check("lo / hi halfway between roots, a tie to the lower", halves and zs[0]["lo"] == 21 and zs[-1]["hi"] == 108)
    check("every zone: <= 24 partials, <= 6 beats, velocity 0-127",
          all(len(z["partials"]) <= 24 and len(z["beats"]) <= 6 and (z["vlo"], z["vhi"]) == (0, 127) for z in zs))
    check("attack offsets multiples of 128", all(z["off"] % 128 == 0 for z in zs))
    check("attack samples = round(max(80 ms, L + 60 ms) * 22050) +-1",
          all(abs(z["n"] - round(max(0.080, z["L"] / 22050 + 0.060) * 22050)) <= 1 for z in zs))
    check("t_x + L == attack samples, every zone", all(z["tx"] + z["L"] == z["n"] for z in zs))
    print("   attacks", [z["n"] for z in zs], "partials", sum(len(z["partials"]) for z in zs),
          "beats", sum(len(z["beats"]) for z in zs))


def test_frequencies():
    zs = hc.parse(REC)["zones"]
    worst, skipped, ok_f0 = 0.0, 0, True
    for z, m in zip(zs, REF["zones"]):
        f0 = hc.zone_f0(z)
        ok_f0 &= m["root"] == z["root"] and abs(f0 / m["f0"] - 1) <= 0.001
        for p, mp in zip(z["partials"], m["partials"]):
            hz = hc.partial_hz(z, p)
            if not hc.audible(hz):
                skipped += 1
                continue
            worst = max(worst, abs(1200 * math.log2(hz / mp["hz"])) if mp["n"] == p["n"] else 99.0)
        ok_f0 &= len(z["partials"]) == len(m["partials"])
    check(f"each partial from the record within 0.6 cent of the measured hz (worst {worst:.3f}, "
          f"{skipped} at >= 10 kHz skipped)", worst <= 0.6)
    check("each zone's record f0 within 0.1 % of the analysis's", ok_f0)


def test_attacks_decode():
    n, ck, adp = hc.parse_atk(ATK)
    zs = hc.parse(REC)["zones"]
    whole = []
    for z in zs:                                # (each zone encoded from the codec's rest, its pad with it)
        whole += sio.ima_decode(adp[z["off"] // 2:], (z["n"] + 127) // 128 * 128)
    ok = True
    for z in zs:
        ok &= hc.decode(adp, ck, z["off"], z["n"]) == sio.ima_decode(adp[z["off"] // 2:], z["n"])
    check("each zone's attack, through its checkpoint, = ima_decode of its bytes from the start", ok)
    blocks = all(hc.decode(adp, ck, b * 128, 128) == whole[b * 128:(b + 1) * 128] for b in range(len(ck)))
    check(f"every block ({len(ck)}) through its own checkpoint, as smp_fill seeks", blocks and len(whole) == n)
    check("the stream: samples a multiple of 128, a checkpoint a block, 64 IMA bytes a block",
          n % 128 == 0 and len(ck) == n // 128 and len(adp) == n // 2)


def test_hammer():
    """X4's hammer is ramped to 1 over the crossfade in both twins: at any setting the hand-over is no step"""
    rec = (ROOT / "tools/hybrid/piano.rec").read_bytes()
    atk = (ROOT / "tools/hybrid/piano.atk").read_bytes()
    z = hc.pick(hc.parse(rec), 60, 100)
    inc = 2 ** ((60 - z["root"]) / 12 - z["fine"] / 12000) * hc.SR / hc.OUT
    ox, oe = int(z["tx"] / inc), int(z["n"] / inc)          # the crossfade, in output samples
    for h in (0, 96, 127):
        d = np.abs(np.diff(hc.render_record(rec, atk, 60, 100, 0.5, {"hammer": h})))
        win = d[ox - 900:oe + 100]
        ref = max(d[441:ox - 900].max(), d[oe + 100:oe + 2305].max())   # the attack before its ramp, or the tail
        check(f"hammer {h}: the join's largest step {win.max():.4f} against {ref:.4f} either side",
              win.max() <= ref * 1.35 + 1e-4)


def test_size():
    check(f"record {len(REC)} B + attack stream {len(ATK)} B = {len(REC) + len(ATK)} B <= 10,800 B",
          0 < len(REC) + len(ATK) <= 10800)


def test_spec():
    """tools/instruments.py: the table's own rules, and the ones a typo would break"""
    check("the table: identities 1..n, the builtin first, exactly one builtin",
          [s["identity"] for s in bs.SETS] == list(range(1, len(bs.SETS) + 1)) and bs.SETS[0]["builtin"] and
          sum(1 for s in bs.SETS if s["builtin"]) == 1)
    g = bs.get("guitar")
    check("guitar's row: identity 2, six roots ascending, a file each, a 10 ms fade floor, not builtin",
          g["identity"] == 2 and g["roots"] == sorted(g["roots"]) and len(g["roots"]) == 6 and
          all(r in g["files"] for r in g["roots"]) and g["min_fade_ms"] == 10 and not g["builtin"] and
          g["naming"] == "plain")
    b = bs.get("bass")
    check(f"bass's row: identity 3, its committed set's six zones, plain naming, roots {b['roots']} ascending, a "
          "file each, not builtin",
          b["identity"] == 3 and len(b["roots"]) == 6 and b["naming"] == "plain" and
          b["roots"] == sorted(b["roots"]) and all(r in b["files"] for r in b["roots"]) and not b["builtin"])
    try:
        bs.get("pianoforte")
        check("an unknown --set is a KeyError", False)
    except KeyError:
        check("an unknown --set is a KeyError", True)

    def refused(what, edit):
        s = copy.deepcopy(bs.get("guitar"))
        edit(s)
        try:
            bs.validate(s)
            check(f"the set spec refuses {what}", False)
        except ValueError:
            check(f"the set spec refuses {what}", True)
    refused("a fade floor of 0 ms", lambda s: s.update(min_fade_ms=0))
    refused("a root with no file", lambda s: s.update(roots=[40, 58, 80]))
    refused("roots out of order", lambda s: s.update(roots=[58, 40, 76]))
    refused("a gain on a root the set lacks", lambda s: s.update(gain_db={50: 3.0}))
    refused("a VCSL-named set with a files table", lambda s: s.update(naming="vcsl"))


def held_row(**kw):
    """a held row as tools/instruments.py takes it: two straight roots, the motion borrowed from two vibrato takes"""
    s = dict(name="synth", identity=4, family=2, builtin=False, roots=[60, 72], files={60: "r60.wav", 72: "r72.wav"},
             naming="plain", min_fade_ms=40, attack_ms=250, gain_db={}, keep_partials=4,
             source_head=["a synthetic held set (tests/host/held_fixture.py held_take)"], ref="synth_ref.json",
             motion={"kind": "borrow", "src": "vib", "files": {62: "v62.wav", 70: "v70.wav"}, "depth": 0.5},
             straight=True, bright=0.5, src_dirs={"roots": "roots", "vib": "vib"})
    s.update(kw)
    return s


def test_held_spec():
    """tools/instruments.py: a held row's own fields"""
    try:
        bs.validate(held_row())
        check("the set spec takes a held row (family 2, a borrowed motion, keep_partials 4)", True)
    except ValueError as e:
        check(f"the set spec takes a held row ({e})", False)
    for kind in ({"kind": "own"}, {"kind": "take", "files": {60: "a.wav", 72: "b.wav"}}):
        try:
            bs.validate(held_row(motion=kind, keep_partials=12))
            check(f"the set spec takes a held row with motion {kind['kind']!r}, keep_partials 12 (the voice's width)",
                  True)
        except ValueError as e:
            check(f"the set spec takes a held row with motion {kind['kind']!r} ({e})", False)

    def refused(what, edit):
        s = copy.deepcopy(held_row())
        edit(s)
        try:
            bs.validate(s)
            check(f"the set spec refuses {what}", False)
        except ValueError:
            check(f"the set spec refuses {what}", True)
    refused("a held row without motion", lambda s: s.pop("motion"))
    refused("a held row with keep_partials 13", lambda s: s.update(keep_partials=13))
    refused("a held row with keep_partials 17", lambda s: s.update(keep_partials=17))
    refused("a held row with keep_partials 0", lambda s: s.update(keep_partials=0))
    refused("a held row without straight", lambda s: s.pop("straight"))
    refused("a held row without bright", lambda s: s.pop("bright"))
    refused("a motion of an unknown kind", lambda s: s.update(motion={"kind": "guess"}))
    refused("a take without a file for every root", lambda s: s.update(motion={"kind": "take", "files": {60: "a"}}))
    refused("a borrow with no files", lambda s: s["motion"].update(files={}))
    refused("a borrow's depth of 0", lambda s: s["motion"].update(depth=0))
    take = {"kind": "take", "files": {60: "a.wav", 72: "b.wav"}}
    try:
        bs.validate(held_row(motion=dict(take, depth={60: 0.5})))
        check("the set spec takes a take's depth a root ({60: 0.5}); depth_of reads 0.5 there, 1 elsewhere",
              bs.depth_of(dict(take, depth={60: 0.5}), 60) == 0.5 and bs.depth_of(dict(take, depth={60: 0.5}), 72) == 1.0
              and bs.depth_of(take, 60) == 1.0)
    except ValueError as e:
        check(f"the set spec takes a take's depth a root ({e})", False)
    refused("a take's depth naming no root of the set", lambda s: s.update(motion=dict(take, depth={61: 0.5})))
    refused("a take's depth of 0 at a root", lambda s: s.update(motion=dict(take, depth={60: 0})))
    refused("a take's depth over 2 at a root", lambda s: s.update(motion=dict(take, depth={72: 2.5})))
    refused("a borrow with no depth", lambda s: s["motion"].pop("depth"))
    refused("a borrow from a directory src_dirs lacks", lambda s: s["motion"].update(src="nowhere"))
    refused("a family of 3", lambda s: s.update(family=3))
    refused("a keyed row carrying motion", lambda s: s.update(family=1, keep_partials=12))


def vib_depth_spike(depth, rate):
    """the figure hybrid_held.motion's depth_spike reads for a vibrato of `depth` cents at `rate`: the pitch track's
    20 ms average passes G of it, and the 300 ms average (60 points of 5 ms) taken off leaves 1 - H (H its gain at the
    rate, negative above 3.3 Hz)"""
    n, h = 60, 200.0
    H = math.sin(math.pi * rate * n / h) / (n * math.sin(math.pi * rate / h))
    m = int(0.02 * hc.SR)
    G = math.sin(math.pi * rate * m / hc.SR) / (m * math.sin(math.pi * rate / hc.SR))
    return depth * G * (1 - H)


def wav16(path, y, sr=22050):
    import wave
    path.parent.mkdir(parents=True, exist_ok=True)
    pcm = np.clip(np.round(y / np.abs(y).max() * 30000), -32768, 32767).astype("<i2")
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


VIB = {62: (5.5, 16.0), 70: (6.0, 12.0)}             # the borrowed takes: rate (Hz), depth (cents). (Deeper, the
# spike's flicker regression reads +-0.2 dB a cent low: 0.15 at 30 cents, its neighbours' opposite flicker leaking in)


def test_build_held():
    """build_held on tests/host/held_fixture.py's six harmonics written as WAVs: two straight roots (60, 72) gliding
    6 dB to their held levels, the motion borrowed at half depth from vibrato takes at 62 and 70 (each root the
    nearest's: 60 from 62, 72 from 70). The record's motion fields within one code step of the synthetic values
    (vib_depth: the spike's figure, hybrid_held.motion's depth_spike, as build_held writes it), slow_c 0 and slow_db
    the clamp's floor (no wander), flick +-20 (0.2 dB a cent), every last rate 0, and stage 0 reaching the held level"""
    sys.path.insert(0, str(ROOT / "tests/host"))
    import held_fixture as hf
    import hybrid_held as hh
    spec = held_row()
    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        for r in spec["roots"]:
            wav16(src / "roots" / spec["files"][r], hf.held_take(r, glide=6.0))
        for m, (hz, c) in VIB.items():
            wav16(src / "vib" / spec["motion"]["files"][m], hf.held_take(m, vib_hz=hz, vib_c=c))
        rec, atk, measured = hc.build(src, spec)
    s = hc.parse(rec)
    zs = s["zones"]
    check("build_held: family 2, minor 1, identity 4, two zones at 60 and 72",
          (s["family"], s["minor"], s["identity"]) == (2, 1, 4) and [z["root"] for z in zs] == [60, 72])
    near = {60: 62, 72: 70}
    for z, mz in zip(zs, measured["zones"]):
        hz, c = VIB[near[z["root"]]]
        want_d = vib_depth_spike(c, hz) * 0.5 / 0.25
        check(f"zone {z['root']}: vib_rate {z['vib_rate']} (from {near[z['root']]}'s {hz} Hz: {hz / 0.05:.0f}), "
              f"vib_depth {z['vib_depth']} (half the spike's figure: {want_d:.1f}), within one step",
              abs(z["vib_rate"] - hz / 0.05) <= 1 and abs(z["vib_depth"] - want_d) <= 1)
        check(f"zone {z['root']}: onset {z['onset']}, full {z['full']} (the model's 0.25 s, 0.6 s), bright "
              f"{z['bright']} (0.5)", (z["onset"], z["full"], z["bright"]) == (25, 60, 16))
        check(f"zone {z['root']}: slow_c {z['slow_c']} (no wander: 0), slow_db {z['slow_db']} (the floor, "
              f"{hh.SLOW_DB[0]} dB: 20)", z["slow_c"] <= 1 and z["slow_db"] == round(hh.SLOW_DB[0] / 0.02))
        ps = z["partials"]
        check(f"zone {z['root']}: keep_partials' 4 partials, harmonics 1-4 strongest first, no beats",
              [p["n"] for p in ps] == [1, 2, 3, 4] and z["beats"] == [])
        want_f = [hf._partial(p["n"], p["n"] - 1)["flick"] for p in ps]
        check(f"zone {z['root']}: flick {[p['flick'] for p in ps]} within one step of {want_f}",
              all(abs(p["flick"] - f) <= 1 for p, f in zip(ps, want_f)))
        check(f"zone {z['root']}: flick is the measured g in 0.01 dB a cent, exactly",
              [p["flick"] for p in ps] == [round(mp["g"] / 0.01) for mp in mz["partials"]])
        check(f"zone {z['root']}: vib_depth is half the measured depth_spike in 0.25 cent, exactly (not the corrected "
              "depth)", z["vib_depth"] == round(mz["motion"]["depth_spike"] * 0.5 / 0.25) and
              mz["motion"]["scale"] == 0.5)
        check(f"zone {z['root']}: every last rate 0, stage 1 too, t2 = t1 + 1",
              all(p["rates"][1:] == [0, 0] and p["t2"] == p["t1"] + 1 for p in ps))
        t0 = z["tx"] / hc.SR
        worst = 0.0
        for p, mp in zip(ps, mz["partials"]):
            end = -p["level"] / 2 - hc.rate_dbs(p["rates"][0]) * (p["t1"] / 100 - t0)
            worst = max(worst, abs(end - mp["held_db"]))
        check(f"zone {z['root']}: stage 0 ends at the held level (worst {worst:.2f} dB; levels code 0.5 dB)",
              worst <= 0.35)
        check(f"zone {z['root']}: t1 = the join + GLIDE ({p['t1']}, join {t0:.3f} s)",
              all(p["t1"] == round((t0 + hh.GLIDE) * 100) for p in ps))
        check(f"zone {z['root']}: the odd harmonics glide down, the even up (rates {[p['rates'][0] for p in ps]})",
              all((p["rates"][0] > 0) == (p["n"] % 2 == 1) for p in ps))
    test_held_set("synth", (rec, atk, None), spec)
    take = held_row(keep_partials=2, src_dirs={"roots": "roots"},
                    motion={"kind": "take", "files": {60: "t60.wav", 72: "t72.wav"}})
    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        for r, hz in ((60, 5.0), (72, 6.5)):
            wav16(src / "roots" / take["files"][r], hf.held_take(r))
            wav16(src / take["motion"]["files"][r], hf.held_take(r, vib_hz=hz, vib_c=12.0))
        zs = hc.parse(hc.build(src, take)[0])["zones"]
    want = [round(vib_depth_spike(12.0, hz) / 0.25) for hz in (5.0, 6.5)]
    check(f"build_held, a take a root (the source directory's own): vib_rate {[z['vib_rate'] for z in zs]} of "
          f"[100, 130], vib_depth {[z['vib_depth'] for z in zs]} of {want} (whole), two partials",
          all(abs(z["vib_rate"] - w) <= 1 and abs(z["vib_depth"] - d) <= 1 and len(z["partials"]) == 2
              for z, w, d in zip(zs, (100, 130), want)))
    half = dict(take, motion=dict(take["motion"], depth={60: 0.5}))
    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        for r, hz in ((60, 5.0), (72, 6.5)):
            wav16(src / "roots" / take["files"][r], hf.held_take(r))
            wav16(src / take["motion"]["files"][r], hf.held_take(r, vib_hz=hz, vib_c=12.0))
        zh = hc.parse(hc.build(src, half)[0])["zones"]
    check(f"build_held, a take's depth {{60: 0.5}}: zone 60's vib_depth {zh[0]['vib_depth']} is half of "
          f"{zs[0]['vib_depth']} within one code step, zone 72's {zh[1]['vib_depth']} as before ({zs[1]['vib_depth']}), "
          "the rates and partials unchanged",
          abs(zh[0]["vib_depth"] - zs[0]["vib_depth"] / 2) <= 1 and zh[1]["vib_depth"] == zs[1]["vib_depth"] and
          [z["vib_rate"] for z in zh] == [z["vib_rate"] for z in zs] and
          [z["partials"] for z in zh] == [z["partials"] for z in zs])


def test_build_held_noise():
    """build_held keeps harmonics standing over the noise only (Task 5a): the six harmonics with broadband noise at
    -40 dB of the fundamental, keep_partials 12 -> the six, strongest first (the old rule kept six of the noise's bands
    as well)"""
    sys.path.insert(0, str(ROOT / "tests/host"))
    import held_fixture as hf
    import hybrid_held as hh
    spec = held_row(keep_partials=12)
    rng = np.random.default_rng(7)

    def noisy(y):                              # (the fundamental's RMS: LEVELS[0] in 0.5 dB codes, as a sine's)
        return y + rng.standard_normal(len(y)) * 10 ** (-hf.LEVELS[0] / 40) / math.sqrt(2) * 0.01
    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        for r in spec["roots"]:
            wav16(src / "roots" / spec["files"][r], noisy(hf.held_take(r, glide=6.0)))
        for m, (hz, c) in VIB.items():
            wav16(src / "vib" / spec["motion"]["files"][m], noisy(hf.held_take(m, vib_hz=hz, vib_c=c)))
        rec, atk, measured = hc.build(src, spec)
    zs = hc.parse(rec)["zones"]
    for z, mz in zip(zs, measured["zones"]):
        ns = [p["n"] for p in z["partials"]]
        check(f"build_held, noise at -40 dB, keep_partials 12: zone {z['root']} keeps {ns} (the six harmonics)",
              ns == [1, 2, 3, 4, 5, 6])
        check(f"zone {z['root']}: the kept partials {[round(p['held_db'] - p['floor_db']) for p in mz['partials']]} dB "
              f"over their floor (>= {hh.FLOOR_DB})",
              all(p["held_db"] - p["floor_db"] >= hh.FLOOR_DB for p in mz["partials"]))
    test_held_set("noisy", (rec, atk, None), spec)


def test_held_quiet():
    """the held quiet cut (Task 5c): a held note never decays, so the twin's held voice cuts a partial -60 dB under its
    loudest (QUIET_DB_HELD), the keyed voice still -40 (QUIET_DB), and never cuts a partial whose stage 0 still rises
    (judged at its held level). tests/host/held_fixture.py's quiet set: harmonic 7 (about 48 dB under the loudest)
    sounds through the hold, harmonic 8 (about 66 dB under) is cut, harmonic 9 (joining about 69 dB under, rising to
    about 48 dB under) sounds. And build_held keeps
    no harmonic under -60 dB of the zone's loudest held one, though it stands over the floor"""
    sys.path.insert(0, str(ROOT / "tests/host"))
    import held_fixture as hf
    import hybrid_held as hh
    check("the quiet lines: keyed -40 dB, held -60 dB", (hc.QUIET_DB, hc.QUIET_DB_HELD) == (-40.0, -60.0))
    _, atk = hf.voice_set()
    w = int(0.05 * hc.OUT)
    x0 = hc.render_record(hc.serialize(hf.quiet_set(mute=True)), atk, 60, 100, 4.1)
    full = hf.quiet_set()["zones"][0]["partials"]

    def alone(n):                              # (the muted set with harmonic n as the quiet set has it)
        s1 = hf.quiet_set(mute=True)
        ps = s1["zones"][0]["partials"]
        ps[[p["n"] for p in ps].index(n)] = next(p for p in full if p["n"] == n)
        return hc.render_record(hc.serialize(s1), atk, 60, 100, 4.1) - x0
    for n, lh, what in ((7, hf.QUIET[0][1], "held flat"), (9, hf.RISE[2], "joining 69 dB under, rising to it")):
        x = alone(n)
        lv = [hc.db(x[int(t * hc.OUT):int(t * hc.OUT) + w]) for t in (0.5, 1.0, 2.0, 4.0)]
        want = -lh / 2 - 3.01
        check(f"held twin: harmonic {n} (held {-lh / 2} dB, {what}; a sine's RMS {want:.1f}) sounds through the hold: "
              f"{lv} dB at 0.5 1 2 4 s", all(abs(v - want) <= 1.5 for v in lv))
    d8 = alone(8)
    check(f"held twin: harmonic 8 (level {-hf.QUIET[1][1] / 2} dB, 66 dB under) is cut: peak "
          f"{float(np.abs(d8).max()):.2e}", float(np.abs(d8).max()) == 0.0)
    spec = held_row(keep_partials=12)
    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        for r in spec["roots"]:
            wav16(src / "roots" / spec["files"][r], hf.held_take(r, glide=6.0, extra=hf.QUIET))
        for m, (hz, c) in VIB.items():
            wav16(src / "vib" / spec["motion"]["files"][m], hf.held_take(m, vib_hz=hz, vib_c=c))
        rec, atk, measured = hc.build(src, spec)
        yr = hc._pcm(hc._device_y(src / "roots" / spec["files"][60])[0])
    tr = hh.track(yr, 60)
    held = hh.held_levels(tr)
    under = 20 * np.log10(held[7] / held.max())
    check(f"build_held: harmonic 8 of the source stands over its floor ({bool(hh.over_floor(yr, tr)[7])}) "
          f"{under:.1f} dB under the loudest", bool(hh.over_floor(yr, tr)[7]) and under < -60.0)
    for z, mz in zip(hc.parse(rec)["zones"], measured["zones"]):
        ns = [p["n"] for p in z["partials"]]
        top = max(p["held_db"] for p in mz["partials"])
        check(f"build_held, keep_partials 12: zone {z['root']} keeps {ns} (harmonic 7 at about -49 dB, not 8 at -67: "
              f"the held quiet line, {min(p['held_db'] for p in mz['partials']) - top:.1f} dB the quietest kept)",
              ns == [1, 2, 3, 4, 5, 6, 7] and all(p["held_db"] - top >= hc.QUIET_DB_HELD for p in mz["partials"]))


def test_held_set(name, files=None, spec=None):
    """a held set, as tools/hybrid_cal.py --set <name> committed it (or as `files` holds it): the keyed set's checks
    with family 2, minor 1, no beats, every last rate 0, at most the row's keep_partials, and 20 KB a set (the design's §7 said 18)"""
    g = spec or bs.get(name)
    rec, atk, ref = files or set_files(name)
    s = hc.parse(rec)
    zs = s["zones"]
    check(f"{name}.rec parses: {len(g['roots'])} zones, family held, identity {g['identity']}, minor 1",
          len(zs) == len(g["roots"]) and s["family"] == 2 and s["identity"] == g["identity"] and s["minor"] == 1)
    check(f"its roots: {g['roots']}, one zone each", [z["root"] for z in zs] == g["roots"])
    cover = [0] * 128
    for z in zs:
        for m in range(z["lo"], z["hi"] + 1):
            cover[m] += 1
    check("its zones cover 21-108 once, nothing outside", cover[21:109] == [1] * 88 and sum(cover) == 88)
    n, ck, adp = hc.parse_atk(atk)
    check(f"its attack stream: {len(ck)} checkpoints, {n} samples, a multiple of 128",
          n % 128 == 0 and len(ck) == n // 128 and len(adp) == n // 2)
    check("each zone's attack decodes through its checkpoint",
          all(hc.decode(adp, ck, z["off"], z["n"]) == sio.ima_decode(adp[z["off"] // 2:], z["n"]) for z in zs))
    check(f"every zone: 1 to the row's {g['keep_partials']} partials (a held set keeps its coherent harmonics only: "
          f"{[len(z['partials']) for z in zs]}), no beats, velocity 0-127, offsets a multiple of 128",
          all(1 <= len(z["partials"]) <= g["keep_partials"] and not z["beats"] and (z["vlo"], z["vhi"]) == (0, 127)
              and z["off"] % 128 == 0 for z in zs))
    check("every partial's last rate 0 (only the damper ends a held note)",
          all(p["rates"][2] == 0 for z in zs for p in z["partials"]))
    check("t_x + L == attack samples, every zone", all(z["tx"] + z["L"] == z["n"] for z in zs))
    total = len(rec) + len(atk)
    check(f"the set's {total} B + its 24 B entry = {total + 24} B, within 20 KB a set (the design's 18 KB, raised by "
          "the controller's ruling, 2026-11-19; the region's fit stays binding)",
          total + 24 <= 20 * 1024)
    if ref is not None:
        check(f"its fixture: one zone row a zone ({len(ref['zones'])} of {len(zs)})", len(ref["zones"]) == len(zs))
        worst, ok_f0 = 0.0, True
        for z, m in zip(zs, ref["zones"]):
            ok_f0 &= m["root"] == z["root"] and abs(hc.zone_f0(z) / m["f0"] - 1) <= 0.001
            for p, mp in zip(z["partials"], m["partials"]):
                hz = hc.partial_hz(z, p)
                worst = max(worst, abs(1200 * math.log2(hz / mp["hz"])) if mp["n"] == p["n"] else 0.0)
            ok_f0 &= len(z["partials"]) == len(m["partials"])
        check(f"its fixture: every partial within 0.6 cent of the measured hz (worst {worst:.3f})", worst <= 0.6)
        check("its fixture: each zone's record f0 within 0.1 % of the analysis's", ok_f0)
    print(f"   {name}: attacks {[z['n'] for z in zs]}, partials {sum(len(z['partials']) for z in zs)}, "
          f"record {len(rec)} B + stream {len(atk)} B, set {total} B, with its entry {total + 24} B")


def test_rebuild():
    """the piano through the set spec, whole: the bytes tools/hybrid_cal.py committed (the spec cannot move grand)"""
    if not SRC.is_dir():
        print(f"   skip rebuild (no recordings in {SRC}: git-ignored; HYBRID_SRC points at them)")
        return
    import time
    t0 = time.time()
    rec, atk, _ = hc.build(SRC, bs.get("piano"))
    check(f"the piano rebuilt through --set piano is piano.rec byte for byte ({len(rec)} B, {time.time() - t0:.0f} s)",
          rec == REC)
    check(f"   ...and its attack stream is piano.atk byte for byte ({len(atk)} B)", atk == ATK)


def test_instrument_set(name):
    """a region set, as tools/hybrid_cal.py --set <name> committed it: its record, its attacks, its fixture and its
    size against two 4,096 B sectors' payload (the design's §3: a set takes the zones its round demands and the
    sectors that follow), every claim derived from its row in tools/instruments.py"""
    g = bs.get(name)
    rec, atk, ref = set_files(name)
    s = hc.parse(rec)
    zs = s["zones"]
    check(f"{name}.rec parses: {len(g['roots'])} zones, family keys, identity {g['identity']}, minor 0",
          len(zs) == len(g["roots"]) and s["family"] == 1 and s["identity"] == g["identity"] and s["minor"] == 0)
    check(f"its roots: {g['roots']}, one zone each", [z["root"] for z in zs] == g["roots"])
    cover = [0] * 128
    for z in zs:
        for m in range(z["lo"], z["hi"] + 1):
            cover[m] += 1
    check("its zones cover 21-108 once, nothing outside", cover[21:109] == [1] * 88 and sum(cover) == 88)
    halves = all(zs[i]["hi"] == (zs[i]["root"] + zs[i + 1]["root"]) // 2 and zs[i + 1]["lo"] == zs[i]["hi"] + 1
                 for i in range(len(zs) - 1))
    check("lo / hi halfway between the roots, a tie to the lower", halves and zs[0]["lo"] == 21 and
          zs[-1]["hi"] == 108)
    n, ck, adp = hc.parse_atk(atk)
    check(f"its attack stream: {len(ck)} checkpoints, {n} samples, a multiple of 128",
          n % 128 == 0 and len(ck) == n // 128 and len(adp) == n // 2)
    check("each zone's attack decodes through its checkpoint",
          all(hc.decode(adp, ck, z["off"], z["n"]) == sio.ima_decode(adp[z["off"] // 2:], z["n"]) for z in zs))
    cap = min(12, g["keep_partials"] or 24)      # the row's own, under the voice's cap: neither may be exceeded
    check(f"every zone: the row's {cap} partials at most (HYB_KMAX is 12: a voice plays no "
          "more), <= 6 beats, velocity 0-127, offsets a multiple of 128",
          all(len(z["partials"]) <= cap and len(z["beats"]) <= 6 and
              (z["vlo"], z["vhi"]) == (0, 127) and z["off"] % 128 == 0 for z in zs))
    check("t_x + L == attack samples, every zone", all(z["tx"] + z["L"] == z["n"] for z in zs))
    total = len(rec) + len(atk)
    check(f"the set's {total} B + its 24 B entry + the payload's 16 B header = {total + 16 + 24} B, within two "
          "4,096 B sectors' 8,160 B", len(rec) + len(atk) + 24 <= 8160 - 16)
    check(f"its fixture: one zone row a zone ({len(ref['zones'])} of {len(zs)})", len(ref["zones"]) == len(zs))
    worst, ok_f0 = 0.0, True
    for z, m in zip(zs, ref["zones"]):
        ok_f0 &= m["root"] == z["root"] and abs(hc.zone_f0(z) / m["f0"] - 1) <= 0.001
        for p, mp in zip(z["partials"], m["partials"]):
            hz = hc.partial_hz(z, p)
            worst = max(worst, abs(1200 * math.log2(hz / mp["hz"])) if mp["n"] == p["n"] and hc.audible(hz) else 0.0)
        ok_f0 &= len(z["partials"]) == len(m["partials"])
    check(f"its fixture: every partial within 0.6 cent of the measured hz (worst {worst:.3f})", worst <= 0.6)
    check("its fixture: each zone's record f0 within 0.1 % of the analysis's", ok_f0)
    print(f"   {name}: attacks {[z['n'] for z in zs]}, partials {sum(len(z['partials']) for z in zs)}, "
          f"record {len(rec)} B + stream {len(atk)} B, set {total} B, payload {total + 16 + 24} B")


def test_attack_scale():
    files = hc.sources(SRC) if SRC.is_dir() else {}
    if not all(r in files for r in ROOTS):
        print(f"   skip attack-scale (no VCSL sustains in {SRC.relative_to(ROOT)}: git-ignored)")
        return
    import hybrid_spike as hs
    _, ck, adp = hc.parse_atk(ATK)
    worst = 0
    for z in hc.parse(REC)["zones"]:
        ref = hs.load(files[z["root"]])[:z["n"]]
        got = hc.decode(adp, ck, z["off"], z["n"])
        worst = max(worst, max(abs(a - round(b * 32768)) for a, b in zip(got, ref)))
    check(f"each zone's decoded attack = hybrid_spike.load(file)[:tx + lw] within 1 LSB (worst {worst})", worst <= 1)


def test_header():
    """tools/gen_hybrid.py's header (build/gen/hybrid_set.h, the firmware's builtin set): the arrays' bytes are the
    committed files'"""
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / "hybrid_set.h"
        r = subprocess.run([sys.executable, str(ROOT / "tools/gen_hybrid.py"), str(out)], capture_output=True,
                           text=True)
        text = out.read_text() if out.exists() else ""
    if r.returncode or not text:
        check(f"gen_hybrid.py writes the header ({r.stderr.strip()[-60:]})", False)
        return

    def arr(name):
        m = re.search(rf"\b{name}\[(\d+)\][^=]*=\s*\{{([^}}]*)\}};", text)
        if not m:
            return None
        vals = [int(v, 0) for v in re.findall(r"0x[0-9A-Fa-f]+|\d+", m.group(2))]
        return vals if len(vals) == int(m.group(1)) else None

    def define(name):
        m = re.search(rf"^#define {name} (\d+)\b", text, re.M)
        return int(m.group(1)) if m else None
    n, ck, adp = hc.parse_atk(ATK)
    check("the header: HYB_PIANO_REC's bytes = piano.rec, HYB_PIANO_REC_LEN its length",
          arr("HYB_PIANO_REC") == list(REC) and define("HYB_PIANO_REC_LEN") == len(REC))
    check(f"the header: HYB_PIANO_CK = piano.atk's {len(ck)} checkpoints (aligned 4), HYB_PIANO_ADP its "
          f"{len(adp)} IMA bytes", arr("HYB_PIANO_CK") == ck and arr("HYB_PIANO_ADP") == list(adp) and
          re.search(r"static const uint32_t HYB_PIANO_CK\[\d+\] __attribute__\(\(aligned\(4\)\)\)", text) is not None)
    check(f"the header: HYB_PIANO_N = piano.atk's samples ({n})", define("HYB_PIANO_N") == n)


test_round_trip()
test_serialize_raises()
test_rate_code_sat()
test_held_round_trip()
test_held_check_raises()
test_held_render()
test_committed_set()
test_frequencies()
test_attacks_decode()
test_size()
test_header()
test_spec()
test_instrument_set("guitar")
test_instrument_set("bass")
test_instrument_set("ep200")
test_instrument_set("harp")
test_instrument_set("steel")
test_held_spec()
test_build_held()
test_build_held_noise()
test_held_quiet()
for _s in bs.SETS:
    if _s["family"] == 2:
        test_held_set(_s["name"])
test_rebuild()
test_attack_scale()
test_hammer()
print("hybrid cal:", "all ok" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
