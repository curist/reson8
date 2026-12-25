# SPDX-License-Identifier: MPL-2.0
"""The hybrid engine's calibration tool (docs/superpowers/specs/2026-11-12-hybrid-engine-design.md §5, §6; the plan:
docs/superpowers/plans/2026-11-12-hybrid-engine-firmware.md Task 1): a set's root recordings (tools/instruments.py:
the builtin piano's are the eight VCSL Kawai v3 sustains at hybrid_phrases.ROOTS) into a set record (HYB1, what
app/dsp/hybrid.c parses) and one IMA attack stream, through the
spike's own analysis (hybrid_spike.analyse, recipe `tuned`, round 12), and the record's float64 renderer
(render_record: the C voice's twin, compared through tests/fixtures/hybrid_ref.json).

The record, little-endian, every stride from its header (a reader skips the bytes it does not know):
  header 32 B   "HYB1" · u8 minor, family (1 keys, 2 held: a held record is minor 1) · u16 identity (1 piano) · u8 zones, header / zone / partial
                stride · u16 required, optional flags · u16 rate, calibration peak · u8 crossfade rule, beat
                stride · u16 0 · u32 the record's length · u32 CRC-32 (IEEE, this field zero)
  zone 28 B     u8 lo, hi, vel lo, vel hi, root, partials, beats, 0 · i16 fine (0.1 cent), gain (0.01 dB) · u32
                attack offset (samples, a multiple of 128), samples · u16 t_x, L, B x 1e7 · i8 residual dB · u8 0;
                then its partials, then its beats
  held zone 36 B  (family 2) v1's 28, then u8 vib_rate (0.05 Hz) · u8 vib_depth (0.25 cent) · u8 onset (10 ms from note
                start) · u8 full (10 ms from note start, >= onset) · u8 slow_c (0.05 cent) · u8 slow_db (0.02 dB) ·
                u8 bright (1/32) · u8 0; a held zone declares no beats
  partial 10 B  strongest first: u8 n · u8 level (0.5 dB under 0 dBFS at the join) · u8 phase (2 pi / 256) · i8 cents
                from n f0 sqrt(1 + B n^2) · i8 x3 stage rates (dB/s coded sgn(v) (2^(|v|/16) - 1), positive decays) ·
                u8 t1, t2 (10 ms from note start, source time) · u8 0 (a held record's: i8 flick, 0.01 dB per cent;
                a held partial's last stage rate is 0: only the damper ends it)
  beat 2 B      for partial i < beats: u8 rate (0.03 Hz) · u8 depth (/255 x 0.6)
  then extension records (u16 tag, u16 length, data) to the record's length: none in v1
piano.atk: u32 samples · u32 checkpoints · the checkpoints (sampleio's (pred & 0xFFFF) | idx << 16) · the IMA bytes.
Each zone's attack is encoded from the codec's rest (its first checkpoint 0, as hybrid_spike.load encodes the whole
recording), padded to a whole 128-sample block with its last sample (never played).

usage: hybrid_cal.py SRC_DIR OUTDIR [REF_JSON] [--set NAME]
A held set (family 2) is build_held's: the held tail of the 2026-11-18 design (§4, §5d), its motion from the row's source.
Writes OUTDIR/<name>.rec, <name>.atk, SOURCE.txt and REF_JSON (default tests/fixtures/<name>_ref.json). The set --
its roots, its recordings' names, its identity, its fade's floor, its zones' gains and what SOURCE.txt says about the
recordings -- is tools/instruments.py's (the default: the builtin piano, whose files are piano.*). Python + numpy."""
import hashlib
import json
import math
import pathlib
import struct
import sys
import zlib

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import instruments as bs  # noqa: E402
import hybrid_phrases as hp  # noqa: E402
import hybrid_held as hh  # noqa: E402
import hybrid_spike as hs  # noqa: E402
import sampleio  # noqa: E402

MAGIC = b"HYB1"
HDR, ZONE, PART, BEAT = 32, 28, 10, 2                # v1's strides
ZONE_HELD = 36                                       # a held zone's (family 2)
FAM_KEYS, FAM_HELD = 1, 2
HDR_FMT, ZONE_FMT, PART_FMT, BEAT_FMT = "<4sBBHBBBBHHHHBBHII", "<BBBBBBBBhhIIHHHbB", "<BBBbbbbBBb", "<BB"
HELD_FIELDS = ("vib_rate", "vib_depth", "onset", "full", "slow_c", "slow_db", "bright")   # a held zone's last bytes
HELD_FMT = "BBBBBBBB"                                # ZONE_FMT + this: the held row (the last byte 0)
MAX_ZONES, MAX_K, MAX_BEAT, MAX_ATTACK = 32, 24, 6, 8192   # (hybrid.h HYB_MAX_*)
BLK = sampleio.BLK                                   # a checkpoint every 128 samples
SR, OUT = hs.SR, hs.OUT                              # the attack's and the tail's rate; the voice's
FMAX = hs.FMAX                                       # partials played only below this (hyb_audible)
NP_DB = 8.686                                        # a rate in nepers/s (the spike's sig) to dB/s
BEAT_HZ, BEAT_MAX = 0.03, hs.BEAT_MAX                # a beat entry's steps
LATE_FIT = (12.0, 40.0, -85.0)                       # the late rate: a line from the stage's start through the
                                                     # partial's level to 12 s, 40 dB down or -85 dBFS (late_rate)
END_DB = -67.0                                       # a voice ends when its partials' summed level falls under this
QUIET_DB = -40.0                                     # a partial this far under the loudest stops for good (in the tail)
QUIET_DB_HELD = -60.0                                # a held voice's (HYB_QUIET_HELD): a held note never decays, so a
                                                     # partial 40-60 dB under sounds the whole note; build_held keeps none
                                                     # under it
KMAX, KMAX_KEYS = 12, 12                             # a voice's partials at most, the record's strongest first: the two
                                                     # families share one width now (HYB_KMAX and HYB_KMAX_KEYS, which
                                                     # is HYB_KMAX). The twin must agree with the C or the fixtures drift
KNOBS = {"tone": 64, "decay": 64, "damper": 64, "stretch": 64, "motion": 64, "width": 0, "hammer": 64}   # hyb_par_t's
CASES = [(60, 100), (60, 20), (65, 100), (65, 20), (21, 100), (21, 20)]   # hybrid_ref.json's renders
AT = [0.1, 0.5, 1.0, 2.0]                            # their 50 ms windows (s)


def crc_of(rec):
    """the record's CRC-32, its own field taken as zero"""
    return zlib.crc32(rec[:28] + b"\0\0\0\0" + rec[32:]) & 0xFFFFFFFF


def _range(what, v, lo, hi):
    if not (isinstance(v, int) and lo <= v <= hi):
        raise ValueError(f"{what} {v!r} outside {lo}..{hi}")


def check(s):
    """every field's range, in one place: serialize raises rather than clamps"""
    for k, lo, hi in (("minor", 0, 255), ("family", 0, 255), ("identity", 0, 65535), ("req", 0, 65535),
                      ("opt", 0, 65535), ("rate", 1, 65535), ("peak", 1, 65535), ("xfade", 0, 255)):
        _range(k, s[k], lo, hi)
    _range("zones", len(s["zones"]), 1, MAX_ZONES)
    held = s["family"] == FAM_HELD
    if held and s["minor"] < 1:
        raise ValueError("a held record is minor 1 or later")
    for i, z in enumerate(s["zones"]):
        w = f"zone {i}:"
        for k, lo, hi in (("lo", 0, 127), ("hi", z["lo"], 127), ("vlo", 0, 127), ("vhi", z["vlo"], 127),
                          ("root", 0, 127), ("fine", -32768, 32767), ("gain", -32768, 32767),
                          ("off", 0, 0xFFFFFFFF), ("n", 1, MAX_ATTACK), ("tx", 0, 65535), ("L", 1, 65535),
                          ("b7", 0, 65535), ("resid", -128, 127)):
            _range(f"{w} {k}", z[k], lo, hi)
        if z["off"] % BLK:
            raise ValueError(f"{w} attack offset {z['off']} not a multiple of {BLK}")
        if z["tx"] + z["L"] != z["n"]:
            raise ValueError(f"{w} t_x + L = {z['tx'] + z['L']}, the attack {z['n']} samples")
        _range(f"{w} partials", len(z["partials"]), 1, MAX_K)
        _range(f"{w} beats", len(z["beats"]), 0, min(MAX_BEAT, len(z["partials"])))
        if held:
            if z["beats"]:
                raise ValueError(f"{w} a held zone declares no beats")
            for k in HELD_FIELDS:
                if k not in z:
                    raise ValueError(f"{w} a held zone lacks {k}")
                _range(f"{w} {k}", z[k], 0, 255)
            if z["full"] < z["onset"]:
                raise ValueError(f"{w} full {z['full']} < onset {z['onset']}")
        else:
            for k in HELD_FIELDS:
                if k in z:
                    raise ValueError(f"{w} a keyed zone carries {k}")
        for j, p in enumerate(z["partials"]):
            for k, lo, hi in (("n", 1, 255), ("level", 0, 255), ("phase", 0, 255), ("dev", -127, 127),
                              ("t1", 0, 254), ("t2", p["t1"] + 1, 254)):
                _range(f"{w} partial {j} {k}", p[k], lo, hi)
            if held:
                if "flick" not in p:
                    raise ValueError(f"{w} partial {j}: a held partial lacks flick")
                _range(f"{w} partial {j} flick", p["flick"], -127, 127)
            elif "flick" in p:
                raise ValueError(f"{w} partial {j}: a keyed partial carries flick")
            if len(p["rates"]) != 3:
                raise ValueError(f"{w} partial {j}: {len(p['rates'])} rates, not 3")
            for r in p["rates"]:
                _range(f"{w} partial {j} rate", r, -127, 127)
            if held and p["rates"][2] != 0:
                raise ValueError(f"{w} partial {j}: a held partial's last rate is {p['rates'][2]}, not 0")
            if p["rates"][2] < 0:
                raise ValueError(f"{w} partial {j}: its third stage rises ({p['rates'][2]}): a held voice never ends")
        for j, b in enumerate(z["beats"]):
            _range(f"{w} beat {j} rate", b["rate"], 0, 255)
            _range(f"{w} beat {j} depth", b["depth"], 0, 255)


def serialize(s):
    """a set (parse's dict: the stored codes) -> the record's bytes"""
    check(s)
    held = s["family"] == FAM_HELD
    zs = ZONE_HELD if held else ZONE
    body = b""
    for z in s["zones"]:
        body += struct.pack(ZONE_FMT, z["lo"], z["hi"], z["vlo"], z["vhi"], z["root"], len(z["partials"]),
                            len(z["beats"]), 0, z["fine"], z["gain"], z["off"], z["n"], z["tx"], z["L"], z["b7"],
                            z["resid"], 0)
        if held:
            body += struct.pack("<" + HELD_FMT, *(z[k] for k in HELD_FIELDS), 0)
        body += b"".join(struct.pack(PART_FMT, p["n"], p["level"], p["phase"], p["dev"], *p["rates"], p["t1"],
                                     p["t2"], p.get("flick", 0)) for p in z["partials"])
        body += b"".join(struct.pack(BEAT_FMT, b["rate"], b["depth"]) for b in z["beats"])
    rec = struct.pack(HDR_FMT, MAGIC, s["minor"], s["family"], s["identity"], len(s["zones"]), HDR, zs, PART,
                      s["req"], s["opt"], s["rate"], s["peak"], s["xfade"], BEAT, 0, HDR + len(body), 0) + body
    return rec[:28] + struct.pack("<I", crc_of(rec)) + rec[32:]


def parse(rec):
    """the record's bytes -> the set, or ValueError (the whole record refused, never truncated: §6.5)"""
    if len(rec) < HDR or rec[:4] != MAGIC:
        raise ValueError("not a HYB1 record")
    (_, minor, family, ident, nz, hs_, zs, ps, req, opt, rate, peak, xfade, bs, _, ln,
     crc) = struct.unpack_from(HDR_FMT, rec)
    held = family == FAM_HELD
    if ln > len(rec) or hs_ < HDR or zs < (ZONE_HELD if held else ZONE) or ps < PART or bs < BEAT:
        raise ValueError("bad length or strides")
    if held and minor < 1:
        raise ValueError("a held record is minor 1 or later")
    rec = rec[:ln]
    if crc_of(rec) != crc:
        raise ValueError("CRC")
    if req:
        raise ValueError(f"required flags {req:#x}")
    if nz > MAX_ZONES:
        raise ValueError(f"{nz} zones")
    s = {"minor": minor, "family": family, "identity": ident, "req": req, "opt": opt, "rate": rate, "peak": peak,
         "xfade": xfade, "zones": []}
    o = hs_
    for _ in range(nz):
        if o + zs > ln:
            raise ValueError("a zone past the record")
        (lo, hi, vlo, vhi, root, npart, nbeat, _, fine, gain, off, n, tx, L, b7, resid,
         _) = struct.unpack_from(ZONE_FMT, rec, o)
        if npart > MAX_K or nbeat > MAX_BEAT or nbeat > npart or n > MAX_ATTACK:
            raise ValueError("a zone's counts")
        extra = {}
        if held:
            extra = dict(zip(HELD_FIELDS, struct.unpack_from("<7B", rec, o + ZONE)))
        o += zs
        if o + npart * ps + nbeat * bs > ln:
            raise ValueError("a zone's partials past the record")
        parts, beats = [], []
        for _ in range(npart):
            n_, lv, ph, dev, r1, r2, r3, t1, t2, fl = struct.unpack_from(PART_FMT, rec, o)
            parts.append({"n": n_, "level": lv, "phase": ph, "dev": dev, "rates": [r1, r2, r3], "t1": t1, "t2": t2})
            if held:
                parts[-1]["flick"] = fl
            o += ps
        for _ in range(nbeat):
            r, d = struct.unpack_from(BEAT_FMT, rec, o)
            beats.append({"rate": r, "depth": d})
            o += bs
        s["zones"].append({"lo": lo, "hi": hi, "vlo": vlo, "vhi": vhi, "root": root, "fine": fine, "gain": gain,
                           "off": off, "n": n, "tx": tx, "L": L, "b7": b7, "resid": resid, "partials": parts,
                           "beats": beats, **extra})
    return s


def parse_atk(atk):
    """piano.atk -> (samples, checkpoints, IMA bytes)"""
    n, nck = struct.unpack_from("<II", atk)
    ck = list(struct.unpack_from(f"<{nck}I", atk, 8))
    adp = atk[8 + 4 * nck:]
    if nck != (n + BLK - 1) // BLK or len(adp) != (n + 1) // 2:
        raise ValueError("attack stream's sizes")
    return n, ck, adp


def decode(adp, ck, off, n):
    """n samples from sample off (a multiple of BLK), the decoder started at off's checkpoint (dsp/sample.c's way)"""
    v = ck[off // BLK]
    pred, idx, out = v & 0xFFFF, v >> 16, []
    pred -= (pred & 0x8000) << 1
    for i in range(off, off + n):
        pred, idx = sampleio._ima_next(pred, idx, adp[i >> 1] >> 4 * (i & 1) & 15)
        out.append(pred)
    return out


# ---- the stored codes as values (render_record's, test_frequencies', the C reader's)

def rate_code(dbs):
    return int(math.copysign(round(16 * math.log2(1 + abs(dbs))), dbs))


def rate_code_sat(dbs):
    """a keyed stage rate's code held to the byte (+-127, 2^(127/16) - 1 = 245 dB/s), and whether it was held: a
    pluck's fastest partial can decay (or rise) past the byte, and holding it there keeps the set where refusing it
    would lose it. A hold is not one step: the EP200's two (-144, -151: about 511 and 690 dB/s of rise) are held at
    245 dB/s, on partials about 64 dB under their zone's loudest -- the sound the curation's round 2 heard, though no
    round heard them unheld. main() prints each hold with both rates, so a set whose held partial is a loud one is
    seen before it is accepted. The format's own wider range is the to-do's ("the band record's rate range")"""
    v = rate_code(dbs)
    return max(-127, min(127, v)), abs(v) > 127


def rate_dbs(v):
    return math.copysign(2 ** (abs(v) / 16) - 1, v)


def zone_f0(z):
    """the zone's measured f0: the nominal root's moved by fine"""
    return 440.0 * 2 ** ((z["root"] - 69) / 12 + z["fine"] / 12000)


def partial_hz(z, p, stretch=1.0):
    """a partial's frequency at the root (rho 1): n f0 sqrt(1 + B s n^2) 2^(dev/1200)"""
    n = p["n"]
    return n * zone_f0(z) * math.sqrt(1 + z["b7"] * 1e-7 * stretch * n * n) * 2 ** (p["dev"] / 1200)


def audible(hz):
    """hyb_audible: a phasor runs only below FMAX at the frequency it plays"""
    return hz < FMAX


# ---- the set from the recordings

def sources(src, spec=None):
    """the recordings in src by the MIDI note they sound: the set's own file names, or VCSL's (which run an octave
    low: "A#-1" plays A0)"""
    spec = spec or bs.get("piano")
    if spec["naming"] == "vcsl":
        return {hp.sounding(p.name): p for p in sorted(pathlib.Path(src).glob("*.wav"))}
    return {r: pathlib.Path(src) / spec.get("src_dirs", {}).get("roots", "") / spec["files"][r] for r in spec["roots"]}


def motion_sources(src, spec):
    """a held set's motion recordings by the MIDI note they sound (tools/instruments.py `motion`): none for "own" (the
    roots'), a take's under src_dirs' "motion", a borrow's under src_dirs' entry for its src"""
    m = spec["motion"]
    if m["kind"] == "own":
        return {}
    d = pathlib.Path(src) / spec.get("src_dirs", {}).get(m.get("src", "motion"), "")
    return {r: d / f for r, f in sorted(m["files"].items())}


def zone_of(roots, midi):
    """the root whose zone holds midi: boundaries halfway between neighbours, a tie to the lower (hp.zone, for the
    piano's eight)"""
    best = roots[0]
    for r in roots:
        if abs(midi - r) < abs(midi - best):
            best = r
    return best


def device(path, secs=8.0):
    """hybrid_spike.load's int16 before the codec: the onset on, resampled, pre-emphasis, the whole recording's peak
    at 30000 (the scale the tail's |c| was fitted in)"""
    rate, x, _ = sampleio.read_any_wav(pathlib.Path(path))
    x = np.asarray(x, dtype=np.float64)
    i0 = max(0, int(np.argmax(np.abs(x) > 0.01 * np.abs(x).max())) - int(0.002 * rate))
    x = x[i0:i0 + int(secs * rate)]
    return sampleio.to_int16(sampleio.emphasis(sampleio.resample(x.tolist(), rate, SR)))


def late_rate(y, hz, f0, t2, lv2):
    """a partial's last stage (nepers/s, from t2 where its level is lv2 on): the least-squares line from (t2, lv2)
    through its level every 0.5 s, to LATE_FIT's end, until it is LATE_FIT's dB under lv2 (under that, the
    neighbours' leakage) or under the recording's floor. The last stage is held on for as long as the voice rings,
    but the analysis aims it at the 1.5-2.5 s window alone, a second a beating can fill: zone 70's 929 Hz got
    0.02 np/s (317 s to -60 dB; the recording has it 50 dB down by 10 s), zone 60's second partial 1.5 np/s (it
    falls 0.3 past 2.5 s). None (keep the window's) when fewer than three levels count or the line does not fall"""
    t, z = hs.envelope(y, hz, f0, cplx=True)
    t1, span, flo = LATE_FIT
    v0 = 20 * math.log10(max(lv2, 1e-12))
    pts = []
    for a in np.arange(t2 + 0.25, min(t1, t[-1] - 0.5), 0.5):
        v = 20 * math.log10(hs.rms_between(t, z, a, a + 0.5) + 1e-12)
        if v < flo or v < v0 - span:
            break
        pts.append((a + 0.25 - t2, v - v0))
    if len(pts) < 3:
        return None
    d = np.array([a for a, _ in pts]); v = np.array([b for _, b in pts])
    slope = float(np.sum(d * v) / np.sum(d * d))      # (through the stage's start: the level there is the window's)
    return -slope / NP_DB if slope < 0 else None


def build(src, spec=None):
    """the set's roots' recordings -> (record bytes, attack stream bytes, the analysis's measured values); a held set
    (family 2) is build_held's"""
    spec = spec or bs.get("piano")
    if spec["family"] == FAM_HELD:
        return build_held(src, spec)
    files = sources(src, spec)
    zones, att, cks, measured = [], b"", [], {"zones": []}
    clamped = measured["clamped"] = []                # (root, n, stage, the code before rate_code_sat held it)
    for r in spec["roots"]:
        y16 = device(files[r])
        full, _ = sampleio.ima_encode(y16)
        y = np.asarray(sampleio.ima_decode(full, len(y16)), dtype=np.float64) / 32768.0   # = hybrid_spike.load
        an = hs.analyse(y, r, spec["attack_ms"], hs.RICH_DB, hs.RICH_K, own=True, late_free=True,
                        strong_own=hs.STRONG_OWN, tuned=True, lmin=round(spec["min_fade_ms"] * SR / 1000))
        long = np.asarray(device(files[r], secs=LATE_FIT[1] + 1.0), dtype=np.float64) / 32768.0
        for p in an["keep"]:                  # (the late stage: the recording's past 2.5 s)
            lr = late_rate(long, p["hz"], an["f0"], p["mids"][1], p["lv"][1])
            if lr is not None:
                p["sig"][-1] = max(lr, 0.02)
        n = an["tx"] + an["lw"]
        a = y16[:n] + [y16[n - 1]] * (-n % BLK)
        adp, ck = sampleio.ima_encode(a)
        off = len(cks) * BLK
        z = {"lo": min(m for m in range(21, 109) if zone_of(spec["roots"], m) == r),
             "hi": max(m for m in range(21, 109) if zone_of(spec["roots"], m) == r), "vlo": 0, "vhi": 127,
             "root": r,
             "fine": round(12000 * math.log2(an["f0"] / (440.0 * 2 ** ((r - 69) / 12)))),
             "gain": round(spec["gain_db"].get(r, 0.0) * 100), "off": off,
             "n": n, "tx": an["tx"], "L": an["lw"], "b7": round(an["B"] * 1e7), "resid": round(an["resid_db"]),
             "partials": [], "beats": []}
        keep = an["keep"][:spec["keep_partials"]] if spec["keep_partials"] else an["keep"]   # (a voice plays HYB_KMAX)
        for p in keep:                        # (strongest first) dev against the record's own law: f0 and B as stored
            law = p["n"] * zone_f0(z) * math.sqrt(1 + z["b7"] * 1e-7 * p["n"] ** 2)
            c = complex(p["c"])
            rates = []
            for st, sg in enumerate(p["sig"]):
                v, held = rate_code_sat(sg * NP_DB)
                rates.append(v)
                if held:
                    clamped.append((r, p["n"], st, rate_code(sg * NP_DB)))
            z["partials"].append({"n": p["n"], "level": round(-40 * math.log10(abs(c))),
                                  "phase": round(math.atan2(c.imag, c.real) / (2 * math.pi) * 256) % 256,
                                  "dev": round(1200 * math.log2(p["hz"] / law)),
                                  "rates": rates,
                                  "t1": round(p["mids"][0] * 100), "t2": round(p["mids"][1] * 100)})
        z["beats"] = [{"rate": round(p["beat"][0] / BEAT_HZ), "depth": round(p["beat"][1] / BEAT_MAX * 255)}
                      for p in keep[:hs.N_BEAT]]
        zones.append(z)
        att += adp
        cks += ck
        measured["zones"].append({"root": r, "f0": float(an["f0"]), "partials": [{"n": p["n"], "hz": float(p["hz"])}
                                                                                 for p in keep]})
    s = {"minor": 0, "family": spec["family"], "identity": spec["identity"], "req": 0, "opt": 0, "rate": SR,
         "peak": 30000, "xfade": 1, "zones": zones}
    atk = struct.pack(f"<II{len(cks)}I", len(cks) * BLK, len(cks), *cks) + att
    return serialize(s), atk, measured


def _pcm(y16):
    """16-bit samples as float, full scale 1"""
    return np.asarray(y16, dtype=np.float64) / 32768.0


def _device_y(path):
    """a recording as the device holds it (device, then the IMA codec's round trip), float at SR: hybrid_spike.load"""
    y16 = device(path)
    full, _ = sampleio.ima_encode(y16)
    return y16, np.asarray(sampleio.ima_decode(full, len(y16)), dtype=np.float64) / 32768.0


def build_held(src, spec):
    """a held set's roots' recordings -> (record bytes, attack stream bytes, the measured values): the spike's held tail
    (design §4; tools/hybrid_held.py, the model).

    Per root: hybrid_held.track on the recording at the device's rate, before the IMA codec (the codec's error is the
    device's, not the instrument's): its f0 over the steady window is the zone's fine, the partials are its harmonics,
    B 0, dev 0. The join is placed as the keyed build places it (hybrid_spike.analyse: the crossfade at least
    min_fade_ms and 2.5 periods, the attack at least attack_ms and 60 ms before the crossfade), and fitted as the
    spike's renderer fitted it, on the decoded attack the tail continues: every harmonic's amplitude and phase by least
    squares over the crossfade window, at the pitch the recording has in that window (its mean instantaneous f0
    there). The zone keeps at most keep_partials harmonics, strongest by held level (hybrid_held.held_levels), of
    those standing hybrid_held.FLOOR_DB over their band's noise floor (hybrid_held.over_floor; the plan's Task 5a: a
    band at the floor is noise, not a partial) and standing no more than QUIET_DB_HELD (-60 dB) under the zone's loudest
    held harmonic of those (the held voice's quiet cut, HYB_QUIET_HELD: the voice would cut one under it once its glide
    reached it, so the record keeps none the voice cannot hold; one held over the line whose join sits under it rises
    to it uncut, judged at its held level), so a zone may keep fewer; none refuses the root. Each goes from its
    join level (|c| at the window's start, where the tail starts) to its held level over GLIDE: stage 0's rate is the
    change over t1 - the join (t1 = the join + GLIDE, in 10 ms; t2 = t1 + 10 ms), stages 1 and 2 rate 0, so the held
    level holds until the damper. The stage's quantised rate lands within a few hundredths of a dB of the held level;
    the level codes are 0.5 dB.

    The motion (tools/instruments.py `motion`) from hybrid_held.motion of the motion source's track: "own" the root's
    own recording, "take" the root's vibrato take, "borrow" the nearest of another recording's files to the root (a tie
    to the lower) at its depth x the row's depth (a take's or a borrow's `depth`: one factor, or one a root, 1 for a root
    it does not name; it scales vib_depth only, and the voice's flicker, a dB a cent, follows). vib_rate is its rate; **vib_depth is its depth_spike, the spike's
    uncorrected figure** (about 16 % over the corrected `depth` at 5.5 Hz), because that is the scale the four blind
    rounds heard and accepted (controller's ruling, Task 1): the sets reproduce what was heard. flick is its g per
    harmonic (0 for a harmonic the motion source does not track), clamped to the code's +-1.27 dB a cent (the voice's
    flicker is clamped at FLICK_MAX_DB anyway: past that, only a vibrato under 4.7 cents would tell). slow_c and slow_db
    from the root's own track when the row is `straight` (a straight take's wander is the breath's), else from the
    motion source's, clamped as the spike's renderer clamped them (hybrid_held.SLOW_C_MAX, SLOW_DB). onset and full are
    the model's ONSET and FULL, bright the row's guess. Its refusals (a rate past +-127, a level or a field past its
    byte) are the format's, through serialize, as the keyed build's are"""
    files, mfiles = sources(src, spec), motion_sources(src, spec)
    m = spec["motion"]
    zones, att, cks = [], b"", []
    measured = {"zones": []}
    mtracks = {}

    def mtrack(midi):                         # (a borrowed take may serve two roots)
        if midi not in mtracks:
            mtracks[midi] = hh.track(_pcm(device(mfiles[midi])), midi)
        return mtracks[midi]
    for r in spec["roots"]:
        y16, y = _device_y(files[r])
        yr = _pcm(y16)                        # the analysis's: the recording before the codec (its error is ours)
        tr = hh.track(yr, r)
        f0 = tr["f0"]
        lw = max(round(spec["min_fade_ms"] * SR / 1000), int(round(hs.PERIODS * SR / f0)))
        attack_ms = max(spec["attack_ms"], 1000.0 * (lw + int(0.06 * SR)) / SR)
        tx = int(attack_ms * SR / 1000) - lw
        fj = float(np.mean(tr["fin"][tx:tx + lw]))   # the pitch at the join
        k = np.arange(lw)
        cols = []
        for n in range(1, tr["nmax"] + 1):
            om = 2 * np.pi * n * fj / SR
            cols += [np.cos(om * k), -np.sin(om * k)]
        A = np.vstack(cols).T
        sol = np.linalg.lstsq(A, y[tx:tx + lw], rcond=None)[0]
        cj = sol[0::2] + 1j * sol[1::2]
        held = hh.held_levels(tr)
        fl = hh.floor(yr, tr)
        ok = hh.over_floor(yr, tr, fl)
        line = float(np.max(held[ok])) * 10 ** (QUIET_DB_HELD / 20) if ok.any() else 0.0
        keep = [int(i) for i in np.argsort(-held, kind="stable") if ok[i] and held[i] >= line][:spec["keep_partials"]]
        if not keep:
            raise ValueError(f"root {r}: no harmonic stands over the recording's noise")
        fit = A[:, [c for i in keep for c in (2 * i, 2 * i + 1)]] @ sol[[c for i in keep for c in (2 * i, 2 * i + 1)]]
        w = y[tx:tx + lw]
        resid = 10 * math.log10(max(float(np.sum((w - fit) ** 2)), 1e-20) / max(float(np.sum(w ** 2)), 1e-20))
        resid = max(-128, round(resid))       # (the i8's floor: a clean synthetic fit may pass it; the field informs only)
        own = hh.motion(tr)
        if m["kind"] == "own":
            mo, scale = own, 1.0
        else:
            src_m = r if m["kind"] == "take" else zone_of(sorted(mfiles), r)
            mo = hh.motion(mtrack(src_m))
            scale = bs.depth_of(m, r)
        slow = own if spec["straight"] else mo
        slow_c = min(slow["slow_c"], hh.SLOW_C_MAX)
        slow_db = min(max(slow["slow_db"], hh.SLOW_DB[0]), hh.SLOW_DB[1])
        n_att = tx + lw
        a = y16[:n_att] + [y16[n_att - 1]] * (-n_att % BLK)
        adp, ck = sampleio.ima_encode(a)
        z = {"lo": min(q for q in range(21, 109) if zone_of(spec["roots"], q) == r),
             "hi": max(q for q in range(21, 109) if zone_of(spec["roots"], q) == r), "vlo": 0, "vhi": 127,
             "root": r, "fine": round(12000 * math.log2(f0 / (440.0 * 2 ** ((r - 69) / 12)))),
             "gain": round(spec["gain_db"].get(r, 0.0) * 100), "off": len(cks) * BLK,
             "n": n_att, "tx": tx, "L": lw, "b7": 0, "resid": resid, "partials": [], "beats": [],
             "vib_rate": round(mo["rate"] / 0.05), "vib_depth": round(mo["depth_spike"] * scale / 0.25),
             "onset": round(hh.ONSET * 100), "full": round(hh.FULL * 100), "slow_c": round(slow_c / 0.05),
             "slow_db": round(slow_db / 0.02), "bright": round(spec["bright"] * 32)}
        t0 = tx / SR                          # the join: where the tail and its stage 0 start (stage_env's t0)
        t1 = round((t0 + hh.GLIDE) * 100)
        mz = {"root": r, "f0": float(f0), "fj": fj, "partials": [],
              "motion": {"rate": mo["rate"], "depth": mo["depth"], "depth_spike": mo["depth_spike"], "scale": scale,
                         "slow_c": slow["slow_c"], "slow_db": slow["slow_db"]}}
        for i in keep:
            n = i + 1
            c = complex(cj[i])
            c = c if abs(c) >= 1e-6 else (c / abs(c) * 1e-6 if abs(c) else 1e-6)   # (the spike's floor)
            lj = round(-40 * math.log10(abs(c)))
            hdb = 20 * math.log10(max(float(held[i]), 1e-12))
            g = float(mo["g"][i]) if i < len(mo["g"]) else 0.0
            z["partials"].append({"n": n, "level": lj,
                                  "phase": round(math.atan2(c.imag, c.real) / (2 * math.pi) * 256) % 256, "dev": 0,
                                  "rates": [rate_code((-lj / 2 - hdb) / (t1 / 100 - t0)), 0, 0], "t1": t1,
                                  "t2": t1 + 1, "flick": max(-127, min(127, round(g / 0.01)))})
            mz["partials"].append({"n": n, "hz": float(n * f0), "join_db": 20 * math.log10(abs(c)), "held_db": hdb,
                                   "g": g, "floor_db": 20 * math.log10(max(float(fl[i]), 1e-12))})
        zones.append(z)
        att += adp
        cks += ck
        measured["zones"].append(mz)
    s = {"minor": 1, "family": FAM_HELD, "identity": spec["identity"], "req": 0, "opt": 0, "rate": SR,
         "peak": 30000, "xfade": 1, "zones": zones}
    atk = struct.pack(f"<II{len(cks)}I", len(cks) * BLK, len(cks), *cks) + att
    return serialize(s), atk, measured


# ---- the voice, float64 (hybrid.c's twin: the plan's Task 4 algorithm, from the parsed, quantized record)

def pick(s, midi, vel):
    """the zone holding the key and velocity; none: the nearest root's (a tie to the lower)"""
    for z in s["zones"]:
        if z["lo"] <= midi <= z["hi"] and z["vlo"] <= vel <= z["vhi"]:
            return z
    return min(s["zones"], key=lambda z: (abs(midi - z["root"]), z["root"]))


def corner(z, vel, tone):
    """the colour filter's corner (Hz), None: off. Velocity <= 32 at 1.41 f0 (the zone's), >= 96 off, between
    log-linear to 10 kHz; tone (E2) scales the octaves below 10 kHz, x0..x2"""
    if vel >= 96:
        return None
    octs = math.log2(FMAX / (1.41 * zone_f0(z))) * min(1.0, (96 - vel) / 64) * tone / 64
    return FMAX * 2 ** -octs


def corner_c(z, vel, tone):
    """hybrid.c hyb_corner as it is now (the held twin's): off at tone 0; above velocity 96 the corner opens on by the
    same slope and is off only past 18 kHz. (corner, above, is the keyed twin's own and stays: hybrid_ref.json is made
    with it)"""
    if tone <= 0:
        return None
    octs = math.log2(FMAX / (1.41 * zone_f0(z))) * min(1.0, (96 - vel) / 64) * tone / 64
    c = FMAX * 2 ** -octs
    return c if c < 18000.0 else None


def one_pole(fc):
    return 1 - math.exp(-2 * math.pi * fc / OUT)


def colour(x, fc):
    """two cascaded one-poles at the output rate"""
    a = one_pole(fc)
    out = np.empty_like(x)
    y1 = y2 = 0.0
    for i, v in enumerate(x):
        y1 += a * (v - y1)
        y2 += a * (y1 - y2)
        out[i] = y2
    return out


def colour_at(hz, fc):
    """the same response at hz: what a partial gets at note start (level and phase)"""
    a = one_pole(fc)
    h = a / (1 - (1 - a) * np.exp(-2j * math.pi * hz / OUT))
    return complex(h * h)


def stage_env(src_t, t0, p, decay):
    """a partial's level (1 at the tail's start, source time t0) at source times src_t: three stages, each its rate,
    changing at t1 and t2 (from note start)"""
    b1, b2 = p["t1"] / 100, p["t2"] / 100
    edges = [t0, max(b1, t0)]
    edges.append(max(b2, edges[1]))
    e = np.zeros_like(src_t)
    for k, v in enumerate(p["rates"]):
        lo, hi = edges[k], edges[k + 1] if k < 2 else np.inf
        e += rate_dbs(v) / NP_DB * decay * (np.clip(src_t, lo, hi) - lo)
    return np.exp(-e)


def kmax(family):
    """the partials a voice of this family plays at most (hybrid.c hyb_start)"""
    return KMAX if family == FAM_HELD else KMAX_KEYS


# ---- the held voice's control (hybrid.c hyb_motion): once a chunk of CHUNK output samples, the same grid on both sides
CHUNK = 64                                           # synth.h SY_CHUNK
TAIL11 = 3400.0                                      # hybrid.c HYB_TAIL11: the 11.025 kHz tail's line
MOTION_TAU = 0.03                                    # s: the motion knob's slew (a step of X2 on a sounding note)


def noise_coef(hz):
    """a breath noise's one-pole coefficient at the chunk rate, and the factor that makes two of them in cascade on
    uniform noise (variance 1/12) unit variance: var = a^4 (1 + b^2) / (12 (1 - b^2)^3), b = 1 - a,
    1 - b^2 = a (2 - a)"""
    a = 1 - math.exp(-2 * math.pi * hz * CHUNK / OUT)
    b = 1 - a
    return a, math.sqrt(12 * (2 - a) ** 3 / (a * (1 + b * b)))


def held_motion(z, note, nch, motion=64, rate=64):
    """a held zone's motion, chunk by chunk from the note's start: (mv, mb) -- the pitch's offset (cents: the vibrato
    and the slow drift) and the breath's level (dB, before its brightness tilt). Four noises a voice, each an LCG
    (x <- 1664525 x + 1013904223, seeded note*4 + i + 1) through two one-poles at hybrid_held.LP_HZ[i]: n0 the vibrato's
    rate, n1 its depth, n2 the pitch drift, n3 the level. A chunk reads the noises as they stand (all 0 at the start),
    then steps them. `rate` is the held set's X1 (hyb_par_t.stretch read as one): 2 ** ((rate - 64) / 64) of the
    record's own, exactly 1 at 64 (the presets'), so a note at 64 renders as it did"""
    vr, vd = z["vib_rate"] * 0.05, z["vib_depth"] * 0.25
    vr *= 1.0 if rate == 64 else 2 ** ((rate - 64) / 64)
    on, full = z["onset"] * 0.01, z["full"] * 0.01
    sc, sdb = z["slow_c"] * 0.05, z["slow_db"] * 0.02
    co = [noise_coef(f) for f in hh.LP_HZ]
    x = [note * 4 + i + 1 for i in range(4)]
    y1, y2 = [0.0] * 4, [0.0] * 4
    dt, ph, mk = CHUNK / OUT, 0.0, motion / 64
    slew = 1 - math.exp(-dt / MOTION_TAU)
    mv, mb = np.empty(nch), np.empty(nch)
    for c in range(nch):
        t = c * dt
        n = [y2[i] * co[i][1] for i in range(4)]
        env = min(1.0, max(0.0, (t - on) / (full - on))) if full > on else (1.0 if t >= full else 0.0)
        mk += (motion / 64 - mk) * slew
        vib = env * vd * mk * (1 + hh.WANDER[1] * n[1]) * math.sin(2 * math.pi * ph)
        mv[c] = vib + sc * n[2]
        mb[c] = sdb * n[3]
        ph += vr * (1 + hh.WANDER[0] * n[0]) * dt
        ph -= math.floor(ph)
        for i in range(4):
            x[i] = (x[i] * 1664525 + 1013904223) & 0xFFFFFFFF
            u = (x[i] >> 8) / 16777216.0 - 0.5
            y1[i] += co[i][0] * (u - y1[i])
            y2[i] += co[i][0] * (y1[i] - y2[i])
    return mv, mb


def _render_held(z, a, midi, vel, n, k):
    """render_record's held voice: as the keyed one, but its pitch moves by held_motion's mv once a chunk (the attack's
    read and the tail's partials, the tail through hyb_tune's half-cent retune), each partial's level by its flicker
    (flick x mv, clamped to hybrid_held.FLICK_MAX_DB) and the breath (mb, tilted by bright up the partials), and its
    stages run in the record's time, not scaled by the transposition (design §5a)"""
    nch = -(-n // CHUNK)
    mv, mb = held_motion(z, midi, nch, k["motion"], k["stretch"])   # (X1: the vibrato's rate)
    rt = 2 ** ((midi + mv / 100 - z["root"]) / 12 - z["fine"] / 12000)
    rw, r = np.empty(nch), rt[0]
    for c in range(nch):                              # (the tail retunes past half a cent of where it was)
        if abs(math.log2(rt[c] / r)) > 0.5 / 1200:
            r = rt[c]
        rw[c] = r
    rho0 = rt[0]
    fc = corner_c(z, vel, k["tone"])
    inc = np.repeat(rt * SR / OUT, CHUNK)[:n]
    apos = np.concatenate(([0.0], np.cumsum(inc)[:-1]))
    att = np.interp(apos, np.arange(z["n"]), a, right=0.0)
    if fc:
        m = min(n, int(np.searchsorted(apos, z["n"])) + 2)
        att[:m] = colour(att[:m], fc)
    att *= 1.0 + (k["hammer"] / 64.0 - 1.0) * np.clip((z["tx"] - apos) / min(z["L"], z["tx"]), 0.0, 1.0)
    g = np.clip((apos - z["tx"]) / z["L"], 0.0, 1.0)
    parts = z["partials"][:KMAX]
    nk = len(parts)
    # the tail's rate as hyb_tune chooses it (11.025 kHz when at most two partials sit over 3.4 kHz), and the partials
    # it plays, decided at the start: a held voice keeps them across its vibrato (no partial gated on and off at the line).
    # The 11.025 kHz tail's 4x read is flat to 3 kHz, so that tail is evaluated here at every output sample (r 2), not
    # read linearly between 22.05 kHz samples (r 1: the 22.05 kHz tail's own read)
    # (a held voice's stretch multiplier is 1.0: X1 is its vibrato's rate, so the record's b7 as measured is the only
    # inharmonicity)
    lost = sum(partial_hz(z, p, 1.0) * rho0 > TAIL11 for p in parts)
    fmax, r = (TAIL11, 2) if lost <= 2 else (FMAX, 1)
    n22 = n // 2 + 2
    kk = np.arange(n22 * r) / r                       # (tail samples at 22.05 kHz)
    j = kk - z["tx"] / rho0
    on = j >= 0
    ck = np.minimum((kk * 2 // CHUNK).astype(int), nch - 1)[on]
    src_t = z["tx"] / SR + j[on] / SR                 # (the record's time: not scaled by rho)
    decay = 4 ** ((k["decay"] - 64) / 64)
    tail, lvl = np.zeros(len(kk)), np.zeros(len(kk))
    amps = []
    for q, p in enumerate(parts):
        hz0 = partial_hz(z, p, 1.0)
        if not hz0 * rho0 < fmax:
            continue
        c = 10 ** (-p["level"] / 40) * complex(math.cos(2 * math.pi * p["phase"] / 256),
                                                math.sin(2 * math.pi * p["phase"] / 256))
        if fc:
            c *= colour_at(hz0 * rho0, fc)
        fl = np.clip(p["flick"] * 0.01 * mv[ck], -hh.FLICK_MAX_DB, hh.FLICK_MAX_DB)
        br = mb[ck] * (1 + z["bright"] / 32 * q / (nk - 1) if nk > 1 else 1.0)
        amp = abs(c) * stage_env(src_t, z["tx"] / SR, p, decay) * 10 ** ((fl + br) / 20)
        w = 2 * math.pi * hz0 * rw[ck] / SR / r
        ph = math.atan2(c.imag, c.real) + w[0] * r * j[on][0] + np.concatenate(([0.0], np.cumsum(w[:-1])))
        r0 = (p.get("rates_db") or [rate_dbs(v) for v in p["rates"]])[0]
        rise = src_t < max(p["t1"] / 100, z["tx"] / SR) if r0 < 0 else np.zeros(len(src_t), dtype=bool)
        amps.append((amp, ph, rise))
    top = np.max([a_ for a_, _, _ in amps], axis=0) if amps else np.zeros(int(on.sum()))
    for amp, ph, rise in amps:                        # (a partial whose stage 0 still rises is judged at its held
        quiet = np.nonzero((amp < top * 10 ** (QUIET_DB_HELD / 20)) & ~rise)[0]   # level: not cut on the way up)
        if len(quiet):
            amp = amp.copy()
            amp[quiet[0]:] = 0.0
        lvl[on] += amp
        tail[on] += amp * np.cos(ph)
    out = (att * (1 - g) + np.interp(np.arange(n) / 2.0, kk, tail) * g) * 10 ** (z["gain"] / 2000)
    after = kk >= z["n"] / rho0
    quiet = np.nonzero(after & (lvl < 10 ** (END_DB / 20)))[0]
    if len(quiet):
        out[int(2 * kk[quiet[0]]):] = 0.0
    return out


def render_record(rec, atk, midi, vel, secs, knobs=None):
    """a note held secs seconds, at 44,100 Hz: the attack (its zone's samples at rho, coloured, hammer before t_x),
    crossfaded linearly over [t_x, t_x + L] / rho to the tail (its partials as phasors at 22,050 Hz, upsampled x2),
    the zone's gain on the whole voice; silent once the partials' summed level is under END_DB after the attack.
    No release here (the damper acts on released notes). A held set (family 2) is _render_held's"""
    s = parse(rec)
    _, ck, adp = parse_atk(atk)
    k = dict(KNOBS, **(knobs or {}))
    z = pick(s, midi, vel)
    n = int(round(secs * OUT))
    if s["family"] == FAM_HELD:
        return _render_held(z, np.asarray(decode(adp, ck, z["off"], z["n"]), dtype=np.float64) / 32768.0, midi, vel,
                            n, k)
    n22 = n // 2 + 2
    rho = 2 ** ((midi - z["root"]) / 12 - z["fine"] / 12000)
    inc = rho * SR / OUT
    fc = corner(z, vel, k["tone"])
    i = np.arange(n)
    ox, oe = z["tx"] / inc, z["n"] / inc
    a = np.asarray(decode(adp, ck, z["off"], z["n"]), dtype=np.float64) / 32768.0
    att = np.interp(i * inc, np.arange(z["n"]), a, right=0.0)
    if fc:
        m = min(n, int(math.ceil(oe)) + 2)
        att[:m] = colour(att[:m], fc)
    att *= 1.0 + (k["hammer"] / 64.0 - 1.0) * np.clip((z["tx"] - i * inc) / min(z["L"], z["tx"]), 0.0, 1.0)  # (X4, ramped
    # back to 1 over the crossfade: a step at t_x/rho would click at every other setting)
    g = np.clip((i - ox) / (oe - ox), 0.0, 1.0)
    j = np.arange(n22) - z["tx"] / rho
    on = j >= 0
    tt = j[on] / SR                                   # output time since the tail's start
    src_t = z["tx"] / SR + tt * rho                   # the source's time: the envelope moves with the key
    tail, lvl = np.zeros(n22), np.zeros(n22)
    decay = 4 ** ((k["decay"] - 64) / 64)
    parts = []
    for q, p in enumerate(z["partials"][:KMAX_KEYS]):
        hz = partial_hz(z, p, k["stretch"] / 64) * rho
        if not audible(hz):
            continue
        c = 10 ** (-p["level"] / 40) * complex(math.cos(2 * math.pi * p["phase"] / 256),
                                                math.sin(2 * math.pi * p["phase"] / 256))
        if fc:
            c *= colour_at(hz, fc)
        env = stage_env(src_t, z["tx"] / SR, p, decay)
        parts.append((q, hz, c, env))
    top = np.max([abs(c) * env for _, _, c, env in parts], axis=0) if parts else np.zeros(len(tt))
    for q, hz, c, env in parts:
        quiet = np.nonzero(abs(c) * env < top * 10 ** (QUIET_DB / 20))[0]   # (hybrid.c: once a 64-sample chunk)
        if len(quiet):
            env = env.copy()
            env[quiet[0]:] = 0.0
        lvl[on] += abs(c) * env
        if q < len(z["beats"]):
            b = z["beats"][q]
            depth = b["depth"] / 255 * BEAT_MAX * k["motion"] / 64          # (X2: x0..x2; the rate unscaled by rho)
            env = env * (1 + depth * np.sin(2 * math.pi * b["rate"] * BEAT_HZ * tt))
        tail[on] += np.real(c * np.exp(2j * math.pi * hz / SR * j[on])) * env
    out = (att * (1 - g) + np.interp(i / 2.0, np.arange(n22), tail) * g) * 10 ** (z["gain"] / 2000)
    after = np.arange(n22) >= z["n"] / rho
    quiet = np.nonzero(after & (lvl < 10 ** (END_DB / 20)))[0]
    if len(quiet):
        out[2 * quiet[0]:] = 0.0
    return out


def db(x):
    return round(20 * math.log10(math.sqrt(float(np.mean(x ** 2))) + 1e-12), 4)


def held_cases(s):
    """a held set's reference cases, within its own range (the keyed CASES reach MIDI 21, where a held set's tail,
    transposed down from its lowest root, starts past the render): its lowest root at velocity 100 and 20, the first
    zone's top edge (the farthest a note is transposed up there), the middle root, and its highest root at 100 and 20"""
    zs = s["zones"]
    return [(zs[0]["root"], 100), (zs[0]["root"], 20), (zs[0]["hi"], 100), (zs[len(zs) // 2]["root"], 100),
            (zs[-1]["root"], 100), (zs[-1]["root"], 20)]


def reference(rec, atk, measured, spec=None):
    """<set>_ref.json: for each case the RMS (dB) of 10 ms before the crossfade's start and after its end, and of 50 ms
    from each of AT; the zones' measured f0 and partials (before quantization). A held set's cases are held_cases, each
    rendered at least to 0.1 s past its crossfade's 10 ms window"""
    spec = spec or bs.get("piano")
    s, cases = parse(rec), []
    for midi, vel in (held_cases(s) if s["family"] == FAM_HELD else CASES):
        z = pick(s, midi, vel)
        inc = 2 ** ((midi - z["root"]) / 12 - z["fine"] / 12000) * SR / OUT
        x0, x1 = int(round(z["tx"] / inc)), int(round(z["n"] / inc))
        w, w5 = int(0.010 * OUT), int(0.050 * OUT)
        x = render_record(rec, atk, midi, vel, max(max(AT) + 0.1, (x1 + w) / OUT + 0.1))   # (past the join, held)
        cases.append({"midi": midi, "vel": vel, "root": z["root"], "x0": x0, "x1": x1, "before_db": db(x[x0 - w:x0]),
                      "after_db": db(x[x1:x1 + w]), "at": AT,
                      "at_db": [db(x[int(round(t * OUT)):int(round(t * OUT)) + w5]) for t in AT]})
    return {"about": f"tools/hybrid_cal.py render_record of tools/hybrid/{spec['name']}.{{rec,atk}} (44,100 Hz, the "
                     "knobs at 64, held): 10 ms windows [x0 - 441, x0) and [x1, x1 + 441) around the crossfade, 50 ms "
                     "from each of at (s); zones: the analysis's measured f0 and partial hz, before quantization",
            "cases": cases, "zones": measured["zones"]}


def main(argv):
    args, name = [], "piano"
    it = iter(argv[1:])
    for a in it:                                  # (--set may come anywhere: it names the set, not a path)
        if a == "--set":
            name = next(it, "")
        else:
            args.append(a)
    if len(args) not in (2, 3):
        sys.exit(__doc__)
    try:
        spec = bs.get(name)
    except KeyError as e:
        sys.exit(f"hybrid_cal: {e.args[0]}")
    src, out = pathlib.Path(args[0]), pathlib.Path(args[1])
    ref = pathlib.Path(args[2]) if len(args) == 3 else pathlib.Path(__file__).resolve().parents[1] / \
        "tests/fixtures" / spec["ref"]
    out.mkdir(parents=True, exist_ok=True)
    rec, atk, measured = build(src, spec)
    for r, n, st, v in measured.get("clamped", []):
        h = max(-127, min(127, v))
        print(f"{spec['name']}: root {r} partial n {n} stage {st}: rate code {v} ({rate_dbs(v):+.0f} dB/s) held at {h} "
              f"({rate_dbs(h):+.0f} dB/s)")
    (out / f"{spec['name']}.rec").write_bytes(rec)
    (out / f"{spec['name']}.atk").write_bytes(atk)
    files = sources(src, spec)
    lines = list(spec["source_head"]) + [""]
    for r in spec["roots"]:
        lines.append(f"{r:4d}  {files[r].name}  {hashlib.sha256(files[r].read_bytes()).hexdigest()}")
    mfiles = motion_sources(src, spec) if spec["family"] == FAM_HELD else {}
    if mfiles:                                    # (a held set's motion: what its vibrato and flicker are measured from)
        lines += ["", f"the motion ({spec['motion']['kind']}) is measured from these (MIDI note, file, SHA-256):"]
        for r, f in mfiles.items():
            lines.append(f"{r:4d}  {f.name}  {hashlib.sha256(f.read_bytes()).hexdigest()}")
    (out / "SOURCE.txt").write_text("\n".join(lines) + "\n")
    ref.write_text(json.dumps(reference(rec, atk, measured, spec), indent=1) + "\n")
    s = parse(rec)
    print(f"{spec['name']}: record {len(rec)} B ({sum(len(z['partials']) for z in s['zones'])} partials, "
          f"{sum(len(z['beats']) for z in s['zones'])} beats), attacks {[z['n'] for z in s['zones']]}, "
          f"stream {len(atk)} B ({parse_atk(atk)[0]} samples), total {len(rec) + len(atk)} B")


if __name__ == "__main__":
    main(sys.argv)
