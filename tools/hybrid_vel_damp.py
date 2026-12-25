"""Velocity and damper through the hybrid spike (design: docs/superpowers/specs/2026-11-12-hybrid-engine-design.md
§4.3, §4.4 "Velocity", §9a round 14). Every clip through the FM-1's sample path (hybrid_spike.load), recipe `fixed`.

Velocity, untransposed roots C2, C4, G#5 (VCSL Kawai v1 soft, v3, v4 hard), the real key at that velocity as reference:
  own        the hybrid from the key's own layer (an expansion's velocity zone)
  colour     soft: the hybrid from v3 through a two-pole low-pass (two one-poles, 12 dB/octave) at K times the key's
             f0, K fitted once for all three keys (a one-pole, the plan's, can't reach v1: 20-40 dB down from 2-8 x f0)
  level      the hybrid from v3, level only
Damper, untransposed roots C1, C2, C4, C6, a note released at 1.0 s; the reference is the key's v3 sustain until the
release, then its VCSL release recording (the damped strings and the key's thump), matched in level at the release:
  sampler    the recording itself, the spike's fixed release (T60 0.4 s)
  fade       the hybrid with that same fixed release
  damper     the hybrid with the measured damper: every partial's rate plus sigma_D (DAMP_DB, uniform over partials)

usage: hybrid_vel_damp.py OUTDIR V3_DIR LAYERS_DIR
Writes OUTDIR/{soft,hard,rel}-<note>-<clip>.wav and OUTDIR/report.json. Python + numpy only."""
import json
import pathlib
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import hybrid_phrases as hp  # noqa: E402
import hybrid_spike as hs  # noqa: E402

VEL_KEYS = [36, 60, 80]
REL_KEYS = [24, 36, 60, 84]
HOLD_V, HOLD_R = 2.0, 1.0
REL_T60 = 0.4


def damp_db(midi):
    """the damper's extra decay (dB/s, every partial alike), measured on VCSL Kawai's v3 release recordings
    (C1 ~100, C2..C6 130-170, no clear dependence on the partial's frequency): 100 up to C1, 150 from C2"""
    return 100.0 + 50.0 * float(np.clip((midi - 24) / 12.0, 0.0, 1.0))


def files(d, layer):
    return {hp.sounding(p.name): p for p in pathlib.Path(d).glob(f"GPiano_sus_*_{layer}_rr1_Player.wav")}


def hybrid(y, midi, hold):
    an = hs.analyse(y, midi, hs.ATTACK_MS, hs.RICH_DB, hs.RICH_K, own=True, late_free=True,
                    strong_own=hs.STRONG_OWN, tuned=True)
    outs, _ = hs.render(y, an, 1.0, beat_rho=False, hold=hold)
    return outs


def held(y, n):
    """an unreleased voice: render's output before its release"""
    return y[:n]


def onepole(x, hz, rate=hs.OUT):
    a = 1.0 - np.exp(-2 * np.pi * hz / rate)
    out = np.empty_like(x)
    s = 0.0
    for i, v in enumerate(x):
        s += a * (v - s)
        out[i] = s
    return out


def bands(x, rate, t0=0.0, t1=0.3):
    """1/3-octave levels (dB) 100 Hz..8 kHz of x between t0 and t1"""
    seg = x[int(t0 * rate):int(t1 * rate)]
    P = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
    fr = np.fft.rfftfreq(len(seg), 1.0 / rate)
    c = 100 * 2 ** (np.arange(0, 19) / 3)
    return np.array([10 * np.log10(P[(fr >= f / 2 ** (1 / 6)) & (fr < f * 2 ** (1 / 6))].sum() + 1e-20) for f in c])


def tilt_err(a, b, top=15):
    """the RMS difference of two spectra's shapes, 100 Hz..2.5 kHz (above, v1's partials sit under its noise floor)"""
    d = (bands(a, hs.OUT) - bands(b, hs.OUT))[:top]
    d -= d.mean()
    return float(np.sqrt(np.mean(d ** 2)))


def rms(x, t0=0.0, t1=0.5):
    return float(np.sqrt(np.mean(x[int(t0 * hs.OUT):int(t1 * hs.OUT)] ** 2)) + 1e-12)


def main(argv):
    out = pathlib.Path(argv[1])
    out.mkdir(parents=True, exist_ok=True)
    v3, lay = files(argv[2], "v3"), pathlib.Path(argv[3])
    v1, v4 = files(lay, "v1"), files(lay, "v4")
    rel = {hp.sounding(p.name.replace("_rel_", "_sus_")): p for p in lay.glob("GPiano_rel_*_v3_rr1_Player.wav")}
    report = {"velocity": {}, "damper": {}}
    clips = []
    nv = int((HOLD_V + hs.TAIL) * hs.OUT)
    # velocity: the hybrids, then one low-pass corner for all three soft keys
    soft, hard = {}, {}
    for m in VEL_KEYS:
        h3 = hybrid(hs.load(v3[m]), m, HOLD_V)["beat"]
        soft[m] = {"real": hs.play(hs.load(v1[m]), hs.SR / hs.OUT, nv), "own": hybrid(hs.load(v1[m]), m, HOLD_V)["beat"],
                   "level": h3}
        hard[m] = {"real": hs.play(hs.load(v4[m]), hs.SR / hs.OUT, nv), "own": hybrid(hs.load(v4[m]), m, HOLD_V)["beat"],
                   "level": h3}
    f0 = lambda m: 440 * 2 ** ((m - 69) / 12)
    lp2 = lambda x, hz: onepole(onepole(x, hz), hz)
    grid = [2 ** (i / 4) for i in range(17)]                           # K = 1 .. 16
    errs = [sum(tilt_err(lp2(soft[m]["level"][:int(0.3 * hs.OUT)], k * f0(m)), soft[m]["real"][:int(0.3 * hs.OUT)])
                for m in VEL_KEYS) for k in grid]
    kc = grid[int(np.argmin(errs))]
    report["velocity"]["soft_corner_x_f0"] = round(kc, 2)
    for m in VEL_KEYS:
        soft[m]["colour"] = lp2(soft[m]["level"], kc * f0(m))
        for name, d in (("soft", soft[m]), ("hard", hard[m])):
            ref = d["real"]
            report["velocity"][f"{name}-{hs.note_name(m)}"] = {
                k: round(tilt_err(x, ref), 2) for k, x in d.items() if k != "real"}
            for k, x in d.items():
                y = x * rms(ref) / rms(x) if k != "real" else x
                t = np.arange(len(y)) / hs.OUT
                y = y * np.where(t > HOLD_V, np.exp(-6.91 * (t - HOLD_V) / REL_T60), 1.0)
                clips.append((f"{name}-{hs.note_name(m)}-{k}.wav", y))
    # damper
    nr = int((HOLD_R + 1.2) * hs.OUT)
    t = np.arange(nr) / hs.OUT
    fade = np.where(t > HOLD_R, np.exp(-6.91 * (t - HOLD_R) / REL_T60), 1.0)
    for m in REL_KEYS:
        y = hs.load(v3[m])
        sus = hs.play(y, hs.SR / hs.OUT, nr)
        hyb = hybrid(y, m, 10.0)["beat"][:nr]                            # unreleased
        sd = np.where(t > HOLD_R, 10 ** (-damp_db(m) * (t - HOLD_R) / 20), 1.0)
        r = hs.play(hs.load(rel[m]), hs.SR / hs.OUT, nr)
        i = int(HOLD_R * hs.OUT)
        w = int(0.02 * hs.OUT)
        f0 = 440 * 2 ** ((m - 69) / 12)

        def lvl(x):
            P = np.abs(np.fft.rfft(x * np.hanning(len(x)), 1 << 14))
            fr = np.fft.rfftfreq(1 << 14, 1.0 / hs.OUT)
            return np.sqrt(sum(P[(fr > f0 * h * 0.97) & (fr < f0 * h * 1.03)].max() ** 2 for h in (1, 2, 3)))
        g = lvl(sus[i - w:i]) / lvl(r[:w])
        xf = np.clip((t - HOLD_R) / 0.01, 0, 1)
        ref = sus * (1 - xf) + np.concatenate([np.zeros(i), r[:nr - i]]) * g * xf
        report["damper"][hs.note_name(m)] = {"damper_db_s": damp_db(m), "release_gain_db": round(20 * np.log10(g), 1)}
        for k, x in (("real", ref), ("sampler", sus * fade), ("fade", hyb * fade), ("damper", hyb * sd)):
            clips.append((f"rel-{hs.note_name(m)}-{k}.wav", x if k == "real" else x * rms(ref) / rms(x)))
    gain = 0.89 / max(np.abs(x).max() for _, x in clips)
    for name, x in clips:
        hs.write(out / name, x, gain)
    (out / "report.json").write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))


if __name__ == "__main__":
    main(sys.argv)
