#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The held family's fixtures for the hybrid's host test (tests/host/hybrid_test.c), all written by
tools/hybrid_cal.serialize so the test reads the bytes the calibration tool writes, never bytes transcribed by hand, and
generated on every run (nothing under tests/fixtures/):

  HELD_REC     a two-zone record with every held field at a mid value: the parser's case. Its attacks lie inside the
               builtin piano's stream (offset 0 and 2816, 2759 and 1764 samples), which the test parses it against.
  HELD_VREC    the voice's case (voice_set): two zones, roots 60 and 72, each six harmonics at fixed levels with a
               0.3 s glide (half of them down, half up) to a hold, and the motion: 5.5 Hz, 20 cents, onset 0.25 s, full
               0.6 s, slow_c 2 cents, slow_db 0.6 dB, bright 0.5, flicks +-0.2 dB a cent. Its attacks (HELD_ADP, CK, N)
               are the same six harmonics synthesised, 8,064 samples a zone (0.37 s: HYB_MAX_ATTACK's 8,192 is the
               most a zone may have), so the record and the stream need no recording.
  HELD_WREC    a held zone of 20 partials over HELD_VREC's first attack: more than the voice plays, so the clamp is the
               case (twelve of twenty, HYB_KMAX), and the held voice's 22.05 kHz tail (the twelve it plays are the
               fundamental and the seven harmonics over 3.4 kHz at MIDI 60).
  HELD_W12     HELD_WREC cut to those twelve rows: the voice must render the two bit for bit alike (the clamp is a
               truncation, and trimming a record is how a set's author would obey it).
  HELD_EREC    HELD_VREC's root-60 zone and a 13th harmonic 20 cents under 3,400 Hz: the 11.025 kHz tail's line, which
               the vibrato crosses every cycle.
  HELD_QREC    HELD_VREC's root-60 zone and two quiet partials held flat (no glide, no flick): harmonic 7 about 50 dB
               under the loudest (between the keyed quiet cut's -40 and the held one's -60: it sounds the whole note)
               and harmonic 8 about 66 dB under (past -60: cut); and harmonic 9 joining about 69 dB under, rising over
               its glide to about 48 dB under (judged at its held level: it sounds). HELD_QREC0 the same with all three
               at level 255 (-127.5 dB: cut at once), so QREC - QREC0 is harmonics 7 and 9.
  held_ref.h   the Python twin's windows (tools/hybrid_cal.render_record): 50 ms RMS at 0.5, 1, 2 and 4 s for notes
               60, 64 and 72 at motion 0, 64 and 127, velocity 100; (HELD_XDB) HELD_WREC's and HELD_EREC's MIDI 60
               at motion 64; (HELD_RDB) HELD_VREC at MIDI 60 motion 64 with X1's rate at RATES' two ends; and
               (HELD_QDB) HELD_QREC - HELD_QREC0 at MIDI 60 motion 64: harmonics 7 and 9, 50 ms from 0.5, 1, 2 and 4 s.

  tests/host/held_fixture.py REC.h [REF.h]   (tests/host/hybrid_test.sh runs it; numpy through hybrid_cal)"""
import math
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
import hybrid_cal as hc  # noqa: E402
import sampleio  # noqa: E402


def held_set():
    p = lambda n, lv, fl: {"n": n, "level": lv, "phase": 200, "dev": -46, "rates": [-20, 64, 0], "t1": 17, "t2": 73,
                           "flick": fl}
    held = {"vib_rate": 110, "vib_depth": 60, "onset": 30, "full": 80, "slow_c": 40, "slow_db": 25, "bright": 20}
    return {"minor": 1, "family": hc.FAM_HELD, "identity": 4, "req": 0, "opt": 0, "rate": 22050, "peak": 30000,
            "xfade": 1,
            "zones": [dict({"lo": 21, "hi": 40, "vlo": 0, "vhi": 127, "root": 27, "fine": -227, "gain": 0, "off": 0,
                            "n": 2759, "tx": 1323, "L": 1436, "b7": 2015, "resid": -12,
                            "partials": [p(1, 30, -127), p(2, 47, 0), p(3, 60, 127)], "beats": []}, **held),
                      dict({"lo": 41, "hi": 108, "vlo": 0, "vhi": 127, "root": 60, "fine": -64, "gain": -150,
                            "off": 2816, "n": 1764, "tx": 1323, "L": 441, "b7": 3165, "resid": -16,
                            "partials": [p(1, 30, -53), p(2, 41, 9)], "beats": []}, **held)]}


# the voice's set: what the motion's numbers are in the record's codes
MOTION = {"vib_rate": 110, "vib_depth": 80, "onset": 25, "full": 60, "slow_c": 40, "slow_db": 30, "bright": 16}
ZN, TX = 8064, 4410                           # an attack's samples (63 blocks), the join at 0.2 s
LEVELS = (28, 32, 36, 40, 44, 48)             # 0.5 dB codes: -14 .. -24 dB, the six summing under full scale
PHASES = (0, 40, 80, 120, 160, 200)
GLIDE = (32, -32)                             # the first stage's rate code, alternating: 3 dB/s down, then up
NOTES, MOTIONS, AT = (60, 64, 72), (0, 64, 127), (0.5, 1.0, 2.0, 4.0)
RATES = (0, 127)                              # the held set's X1, its vibrato rate: half the record's, twice it


def _partial(n, j, flick=None):
    return {"n": n, "level": LEVELS[j % 6], "phase": PHASES[j % 6], "dev": 0, "rates": [GLIDE[j % 2], 0, 0],
            "t1": round((TX / 22050 + 0.3) * 100), "t2": round((TX / 22050 + 0.3) * 100) + 1,
            "flick": (20, -20)[j % 2] if flick is None else flick}


def voice_set():
    """(the set, its attack stream as tools/hybrid/<name>.atk's bytes)"""
    zones, att, cks = [], b"", []
    for i, (root, lo, hi) in enumerate(((60, 0, 66), (72, 67, 127))):
        z = dict({"lo": lo, "hi": hi, "vlo": 0, "vhi": 127, "root": root, "fine": 0, "gain": 0, "off": i * ZN,
                  "n": ZN, "tx": TX, "L": ZN - TX, "b7": 0, "resid": 0,
                  "partials": [_partial(n, n - 1) for n in range(1, 7)], "beats": []}, **MOTION)
        f0 = hc.zone_f0(z)
        y = []
        for t in range(ZN):                    # the tail's own phasors run back from the join
            v = sum(10 ** (-p["level"] / 40) * math.cos(2 * math.pi * p["n"] * f0 * (t - TX) / 22050 +
                                                        2 * math.pi * p["phase"] / 256) for p in z["partials"])
            y.append(max(-32768, min(32767, round(v * 32768))))
        adp, ck = sampleio.ima_encode(y)
        zones.append(z)
        att += adp
        cks += ck
    s = {"minor": 1, "family": hc.FAM_HELD, "identity": 4, "req": 0, "opt": 0, "rate": 22050, "peak": 30000,
         "xfade": 1, "zones": zones}
    return s, struct.pack(f"<II{len(cks)}I", len(cks) * 128, len(cks), *cks) + att


def wide12_set():
    """wide_set trimmed to the twelve rows the voice plays: the clamp, as a set's author would obey it"""
    return _one_zone(wide_set()["zones"][0]["partials"][:12])


def _one_zone(partials):
    z = dict(voice_set()[0]["zones"][0], lo=0, hi=127, partials=partials)
    return {"minor": 1, "family": hc.FAM_HELD, "identity": 4, "req": 0, "opt": 0, "rate": 22050, "peak": 30000,
            "xfade": 1, "zones": [z]}


WIDE_ORDER = (1, 2, 3, 4, 5) + tuple(range(14, 21)) + tuple(range(6, 14))   # strongest first, as the tool writes a
                                              # record: the twelve the voice plays are the fundamental and the seven
                                              # over 3.4 kHz at MIDI 60 (so the held 22.05 kHz tail is this case's)


def wide_set():
    """one held zone of 20 partials over the voice set's first attack: two dB a step from -14 dBFS, the sum of all
    twenty under full scale. Twelve are played (HYB_KMAX: the clamp is the case) and they are the fundamental, which
    the vibrato's pitch track reads, and the seven harmonics over 3.4 kHz, which give the voice the 22.05 kHz tail"""
    ps = []
    for i, n in enumerate(WIDE_ORDER):
        p = _partial(n, n - 1, 0)
        p["level"], p["phase"] = 28 + 4 * i, PHASES[i % 6]
        ps.append(p)
    return _one_zone(ps)


def edge_set():
    """the voice set's root-60 zone and a 13th harmonic 20 cents under its own (3,362 Hz at MIDI 60), within the
    vibrato's reach of the 11.025 kHz tail's 3,400 Hz line: a held voice keeps it sounding across the line"""
    ps = [_partial(n, n - 1) for n in range(1, 7)]
    ps.append(dict(_partial(13, 2, 0), dev=-20, rates=[0, 0, 0]))
    return _one_zone(ps)


QUIET = ((7, 126), (8, 162))                  # the quiet set's extra harmonics, level codes: -63 and -81 dB, about
                                              # 50 and 66 dB under the loudest's held -15 dB (harmonic 1, 1 dB down)
RISE = (9, 160, 126)                          # and a harmonic joining at code 160 (-80 dB: about 69 dB under the
                                              # loudest's join) that rises over its glide to a held -63 dB (126)


def quiet_set(mute=False):
    """the voice set's root-60 zone and QUIET's two harmonics held flat (rates 0, flick 0): one between the
    keyed (-40 dB) and the held (-60 dB) quiet cut, one under the held cut; mute puts both at level 255"""
    ps = [_partial(n, n - 1) for n in range(1, 7)]
    for n, lv in QUIET:
        q = dict(_partial(n, 0, 0), level=255 if mute else lv, rates=[0, 0, 0])
        ps.append(q)
    n, lj, lh = RISE                           # (stage 0 rises from lj to lh by t1)
    q = _partial(n, 0, 0)
    q.update(level=255 if mute else lj, rates=[hc.rate_code((lh - lj) / 2 / (q["t1"] / 100 - TX / 22050)), 0, 0])
    ps.append(q)
    return _one_zone(ps)


def held_take(midi, secs=3.5, vib_hz=0.0, vib_c=0.0, glide=0.0, sr=22050, extra=()):
    """the voice set's six harmonics as a recording (float, at sr), for the calibration's synthetic source
    (tests/host/hybrid_cal_test.py test_build_held): the levels LEVELS and phases PHASES, a vibrato of vib_c cents at
    vib_hz rising as the model's does (0 until hybrid_held.ONSET, full from FULL), each harmonic's level following the
    pitch at its flick (+-0.2 dB a cent, _partial's), and a glide: odd harmonics start glide dB over their level, even
    ones glide dB under, each settling with a 0.2 s time constant (the join then sits off the held level). No breath:
    the slow wander is 0, so the calibration's slow_c is 0 and its slow_db the clamp's floor. extra: (n, level code)
    harmonics added flat (no glide, no flicker; QUIET's for the held quiet cut)"""
    import numpy as np
    import hybrid_held as hh
    t = np.arange(int(secs * sr)) / sr
    env = np.clip((t - hh.ONSET) / (hh.FULL - hh.ONSET), 0.0, 1.0)
    cents = vib_c * env * np.sin(2 * np.pi * vib_hz * t)
    phase = 2 * np.pi * np.cumsum(440.0 * 2 ** ((midi - 69) / 12 + cents / 1200)) / sr
    y = np.zeros_like(t)
    for j in range(6):
        p = _partial(j + 1, j)
        d = -p["level"] / 2 + p["flick"] * 0.01 * cents + (1 - 2 * (j % 2)) * glide * np.exp(-t / 0.2)
        y += 10 ** (d / 20) * np.cos((j + 1) * phase + 2 * math.pi * p["phase"] / 256)
    for n, lv in extra:
        y += 10 ** (-lv / 40) * np.cos(n * phase)
    return y


EXTRA = (("HELD_WREC", 60, 64), ("HELD_EREC", 60, 64))   # held_ref.h's other cases: the 22.05 kHz tail, the line


def windows(rec, atk):
    """[note][motion][at]: the twin's 50 ms RMS (dB)"""
    w5 = int(0.050 * hc.OUT)
    out = []
    for note in NOTES:
        row = []
        for m in MOTIONS:
            x = hc.render_record(rec, atk, note, 100, max(AT) + 0.1, {"motion": m})
            row.append([hc.db(x[int(round(t * hc.OUT)):int(round(t * hc.OUT)) + w5]) for t in AT])
        out.append(row)
    return out


def _carr(name, data, ctype="unsigned char", fmt="0x{:02X}", per=16, attr=""):
    body = ",".join(f"{'' if i % per else chr(10)}{fmt.format(b)}" for i, b in enumerate(data))
    return f"static const {ctype} {name}[{len(data)}]{attr} = {{{body}}};\n"


def cfloat(v):
    s = f"{float(v):.6g}"
    return s + "f" if ("." in s or "e" in s or "E" in s) else s + ".0f"


def main(out, ref=None):
    rec = hc.serialize(held_set())
    s, atk = voice_set()
    vrec, wrec, erec = hc.serialize(s), hc.serialize(wide_set()), hc.serialize(edge_set())
    w12 = hc.serialize(wide12_set())
    qrec, qrec0 = hc.serialize(quiet_set()), hc.serialize(quiet_set(mute=True))
    n, ck, adp = hc.parse_atk(atk)
    pathlib.Path(out).write_text(
        "/* SPDX-License-Identifier: MPL-2.0 */\n"
        "/* Generated by tests/host/held_fixture.py (tools/hybrid_cal.serialize): synthetic held records.\n"
        " * Do not edit. */\n"
        "#ifndef HELD_REC_H\n#define HELD_REC_H\n#include <stdint.h>\n"
        + _carr("HELD_REC", rec) + f"#define HELD_REC_LEN {len(rec)}\n"
        + _carr("HELD_VREC", vrec) + f"#define HELD_VREC_LEN {len(vrec)}\n"
        + _carr("HELD_WREC", wrec) + f"#define HELD_WREC_LEN {len(wrec)}\n"
        + _carr("HELD_W12", w12) + f"#define HELD_W12_LEN {len(w12)}\n"
        + _carr("HELD_EREC", erec) + f"#define HELD_EREC_LEN {len(erec)}\n"
        + _carr("HELD_QREC", qrec) + f"#define HELD_QREC_LEN {len(qrec)}\n"
        + _carr("HELD_QREC0", qrec0) + f"#define HELD_QREC0_LEN {len(qrec0)}\n"
        + _carr("HELD_CK", ck, "uint32_t", "0x{:08X}u", 6, " __attribute__((aligned(4)))")
        + _carr("HELD_ADP", adp) + f"#define HELD_N {n}u\n#endif\n")
    print(f"held_rec.h: {len(rec)} B, the voice's {len(vrec)} B + {len(atk)} B of attacks, the wide {len(wrec)} B "
          f"(trimmed {len(w12)} B)")
    if ref:
        w = windows(vrec, atk)
        lines = ["/* SPDX-License-Identifier: MPL-2.0 */",
                 "/* Generated by tests/host/held_fixture.py: tools/hybrid_cal.render_record's 50 ms windows (dB) of",
                 " * HELD_VREC at velocity 100, [note][motion][at]. Do not edit. */",
                 "#ifndef HELD_REF_H", "#define HELD_REF_H",
                 f"static const int HELD_NOTES[{len(NOTES)}] = {{{', '.join(map(str, NOTES))}}};",
                 f"static const int HELD_MOTIONS[{len(MOTIONS)}] = {{{', '.join(map(str, MOTIONS))}}};",
                 f"static const int HELD_RATES[{len(RATES)}] = {{{', '.join(map(str, RATES))}}};",
                 f"static const float HELD_AT[{len(AT)}] = {{{', '.join(cfloat(v) for v in AT)}}};",
                 f"static const float HELD_DB[{len(NOTES)}][{len(MOTIONS)}][{len(AT)}] = {{"]
        for row in w:
            lines.append("    {" + ", ".join("{" + ", ".join(cfloat(v) for v in c) + "}" for c in row) + "},")
        lines += ["};", f"static const float HELD_XDB[{len(EXTRA)}][{len(AT)}] = {{"]
        w5 = int(0.050 * hc.OUT)
        for name, note, m in EXTRA:
            x = hc.render_record({"HELD_WREC": wrec, "HELD_EREC": erec}[name], atk, note, 100, max(AT) + 0.1,
                                 {"motion": m})
            lines.append("    {" + ", ".join(cfloat(hc.db(x[int(round(t * hc.OUT)):int(round(t * hc.OUT)) + w5]))
                                         for t in AT) + "},  /* " + f"{name} MIDI {note} motion {m}" + " */")
        x = hc.render_record(qrec, atk, 60, 100, max(AT) + 0.1, {"motion": 64})
        x = x - hc.render_record(qrec0, atk, 60, 100, max(AT) + 0.1, {"motion": 64})
        qdb = ", ".join(cfloat(hc.db(x[int(round(t * hc.OUT)):int(round(t * hc.OUT)) + w5])) for t in AT)
        lines += ["};",
                  f"static const float HELD_RDB[{len(RATES)}][{len(AT)}] = {{  /* HELD_VREC MIDI 60 motion 64, X1 the rate */"]
        for r in RATES:
            y = hc.render_record(vrec, atk, 60, 100, max(AT) + 0.1, {"motion": 64, "stretch": r})
            lines.append("    {" + ", ".join(cfloat(hc.db(y[int(round(t * hc.OUT)):int(round(t * hc.OUT)) + w5]))
                                            for t in AT) + f"}},  /* rate {r} */")
        lines += ["};", f"static const float HELD_QDB[{len(AT)}] = {{  /* HELD_QREC - HELD_QREC0 MIDI 60 motion 64 */",
                  "    " + qdb, "};", "#endif"]
        pathlib.Path(ref).write_text("\n".join(lines) + "\n")
        print(f"held_ref.h: {len(NOTES) * len(MOTIONS)} motion cases, {len(RATES)} rate cases")


if __name__ == "__main__":
    main(*sys.argv[1:3])
