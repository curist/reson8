# SPDX-License-Identifier: MPL-2.0
"""The pulse pad's ladder and blind pairs (the pulse pad's spec §7, plan Task 6), for the owner's ear.

Rows, A and B in a random order (build/pad/key.json — not to be opened before the marks are in):
  §7.1 the unison ladder: neighbouring rungs of E3 voices, E2 detune 20 against 80, E4 spread 0 against 100 — a
       C3-E3-G3-B3 chord, 4 s, through tools/render_par.c (the real voice path, dry);
  §7.2 the naive saw against the band-limited one (render_par --saw-blep, X4 127) at C2, C4 and C6, unison 1 and 7;
  §7.3 a pulse pad against our LOOM fork's (rated-320) knit `dusty pad` and `ensemble`, and against PM's `pm pad`;
  §7.4 a stab (X1 +3, X2 +7) against trio's `min stab`, a ring patch against trio's `ring bell`.
§7.3-4's references are the renders already under build/assess/ (record 34; this script neither re-renders our LOOM
fork nor reads its code). The pulse plays each reference's own script (its phrase, envelopes, filter and sends) with
the engine set to 4 and the pulse's knobs, through this tree's build/app/host/reson8_host, as 34 §8 did.
Two A = B rows (the same file twice) count how often a difference is marked where there is none. Each pair at one
loudness (the quieter raised to the louder's sounding-frame RMS), peaks at -1 dBFS.
    uv run --with numpy python tools/pad_ladder.py        (tools/pad_ladder.sh builds the renderers first)
"""
import json, random, re, subprocess, sys, tempfile, wave
from pathlib import Path
import numpy as np

R = Path(__file__).resolve().parents[1]
OUT = R / "build/pad"
RENDER = R / "build/host/render_par"
HOST = R / "build/app/host/reson8_host"
LOOM = R / "build/assess/loom/build/presets"     # our LOOM fork's scripts and renders (record 34)
OWN = R / "build/presets"                         # this tree's (PM's pm pad)
SR = 44100
CHORD = [f"0:{n}:100:4000" for n in (48, 52, 55, 59)]
PAD = "a=40 r=80 cut=90 ltype=0 oct=2"            # (reed's sound, a pad's envelope, no LFO: the ladder hears the stack)

# param numbers in a .xy (synth.h's TP_ order): the engine, E1..E4, X1..X4
P_ENG, P_E1, P_E2, P_E3, P_E4, P_X1, P_X2, P_X3, P_X4 = 0, 1, 2, 3, 4, 34, 35, 36, 37
IV = lambda semi: 25 + semi                       # X1 / X2: an interval's byte


def render_par(sets, events, blep=False):
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        cmd = [str(RENDER), f.name, "--preset", "reed"]
        for kv in sets.split():
            cmd += ["--set", kv]
        subprocess.run(cmd + (["--saw-blep"] if blep else []) + events, check=True, capture_output=True)
        x = np.fromfile(f.name, dtype="<f4").astype(np.float64)
    return np.stack([x, x], axis=1)


def read_wav(p):
    with wave.open(str(p)) as w:
        a = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels()).astype(np.float64)
    return a / 32768.0


def host(xy_text):
    d = Path(tempfile.mkdtemp(dir=OUT))
    (d / "x.xy").write_text(re.sub(r"^wav .*$", "wav 900-x.wav", xy_text, flags=re.M))
    subprocess.run([str(HOST), str(d / "x.xy"), str(d)], cwd=R, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   check=True)
    a = read_wav(d / "900-x.wav")
    for p in d.iterdir():
        p.unlink()
    d.rmdir()
    return a


def with_params(xy_text, par):
    for k, v in par.items():
        xy_text, n = re.subn(rf"^param 2 {k} \d+$", f"param 2 {k} {v}", xy_text, flags=re.M)
        if n == 0:
            xy_text = xy_text.replace("tap EDIT\n", f"tap EDIT\nparam 2 {k} {v}\n", 1)
    return xy_text


def pulse_on(xy_path, knobs):
    """the reference's script, its engine the pulse: knobs {param: value}; X1..X4 not given are 0"""
    par = {P_ENG: 4, P_E1: 0, P_E2: 0, P_E3: 0, P_E4: 0, P_X1: 0, P_X2: 0, P_X3: 0, P_X4: 0, **knobs}
    return host(with_params(Path(xy_path).read_text(), par))


def lvl(a):
    m = a.mean(axis=1)
    fr = np.array([np.mean(m[i:i + 2048] ** 2) for i in range(0, max(len(m) - 2048, 1), 1024)])
    return float(np.sqrt(np.mean(fr[fr > fr.max() * 0.01]))) if fr.max() > 0 else 0.0


def save(p, a):
    with wave.open(str(p), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(a, -1, 1) * 32767).astype("<i2").tobytes())


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "listen").mkdir(exist_ok=True)
    for p in (OUT / "listen").glob("*.wav"):
        p.unlink()
    rows = []   # (section, question, label A, render A, label B, render B)

    def ladder(e3a, e2a, e4a, e3b, e2b, e4b, q):
        la, lb = f"voices {e3a + 1}, detune {e2a}, spread {e4a}", f"voices {e3b + 1}, detune {e2b}, spread {e4b}"
        a = render_par(f"{PAD} e3={e3a} e2={e2a} e4={e4a}", CHORD)
        b = render_par(f"{PAD} e3={e3b} e2={e2b} e4={e4b}", CHORD)
        rows.append(("7.1 unison", q, la, a, lb, b))
    ladder(0, 20, 0, 2, 20, 0, "one voice against three, detune 20")
    ladder(2, 20, 0, 4, 20, 0, "three voices against five, detune 20")
    ladder(4, 20, 0, 6, 20, 0, "five voices against seven, detune 20")
    ladder(4, 80, 0, 6, 80, 0, "five voices against seven, detune 80")
    ladder(6, 20, 0, 6, 80, 0, "seven voices: detune 20 against 80")

    for note, name in ((36, "C2"), (60, "C4"), (84, "C6")):
        for e3 in (0, 6):
            sets = f"{PAD} x4=127 e3={e3} e2={40 if e3 else 0}"
            ev = [f"0:{note}:100:2000"]
            rows.append(("7.2 saw", f"the saw at {name}, {e3 + 1} voice{'s' if e3 else ''}: naive against band-limited",
                         "naive", render_par(sets, ev), "band-limited", render_par(sets, ev, blep=True)))

    pad = {P_E1: 20, P_E2: 40, P_E3: 4, P_E4: 100, P_X4: 64}   # (five voices, detune 40, spread, half saw)
    # spread is a pan: render_par's capture is mono, so this rung plays through the app (stereo), on dusty pad's script
    sp = LOOM / "11-knit-dusty_pad.xy"
    rows.append(("7.1 unison", "seven voices, detune 80: spread 0 against 100 (stereo; each note placed)",
                 "spread 0", pulse_on(sp, {**pad, P_E3: 6, P_E2: 80, P_E4: 0}),
                 "spread 100", pulse_on(sp, {**pad, P_E3: 6, P_E2: 80, P_E4: 100})))
    for ref, what in ((LOOM / "11-knit-dusty_pad", "knit dusty pad"), (LOOM / "19-knit-ensemble", "knit ensemble"),
                      (OWN / "13-pm-pm_pad", "PM pm pad")):
        target = read_wav(ref.with_suffix(".wav")) if ref.parent == LOOM else host(ref.with_suffix(".xy").read_text())
        rows.append(("7.3 the pad", f"a pulse pad against {what}", f"reference: {what}", target,
                     "pulse pad (5 voices, detune 40, spread 100, saw 64)", pulse_on(ref.with_suffix(".xy"), pad)))

    stab = {P_X1: IV(3), P_X2: IV(7)}
    ring = {P_X1: IV(7), P_X3: 127}
    for ref, what, knobs, lab in ((LOOM / "142-trio-min_stab", "trio min stab", stab, "pulse stab (osc 2 +3, osc 3 +7)"),
                                  (LOOM / "136-trio-ring_bell", "trio ring bell", ring, "pulse ring (osc 2 +7, ring 127)")):
        rows.append(("7.4 chords and ring", f"a pulse {lab.split()[1]} against {what}", f"reference: {what}",
                     read_wav(ref.with_suffix(".wav")), lab, pulse_on(ref.with_suffix(".xy"), knobs)))

    src = [next(i for i, r in enumerate(rows) if r[1].startswith(w)) for w in ("five voices against seven, detune 20",
                                                                              "a pulse pad against knit dusty pad")]
    for k, side in zip(src, (3, 5)):             # (a control asks its source row's question: two rows ask it, one is A = B)
        rows.append(("control", rows[k][1], "the same file", rows[k][side], "the same file", rows[k][side]))

    rng = random.Random(1118)
    order = list(range(len(rows)))
    rng.shuffle(order)
    key, page = {}, []
    for code, k in enumerate(order):
        sec, q, la, a, lb, b = rows[k]
        n = min(len(a), len(b))
        a, b = a[:n], b[:n]
        g = lvl(a) / max(lvl(b), 1e-12)
        if g < 1.0:
            a = a / g
        else:
            b = b * g
        s = 0.891 / max(np.abs(a).max(), np.abs(b).max(), 1e-12)
        if rng.random() < 0.5:
            la, a, lb, b = lb, b, la, a
        c = f"{code:02d}"
        save(OUT / f"listen/{c}-A.wav", a * s)
        save(OUT / f"listen/{c}-B.wav", b * s)
        silent = [x for x, y in (("A", a), ("B", b)) if lvl(y) == 0.0]
        if silent:
            sys.exit(f"pad_ladder: row {c} ({q}): {', '.join(silent)} silent")
        key[c] = {"section": sec, "question": q, "A": la, "B": lb}
        page.append({"code": c, "question": q,
                     "section": sec if sec != "control" else rows[src[0] if q == rows[src[0]][1] else src[1]][0]})
    json.dump(key, open(OUT / "key.json", "w"), indent=1)
    tpl = (R / "tools/pad_ladder.html").read_text()
    lede = ("Nineteen pairs. Each row asks one thing, but A and B are in a random order, and some rows are controls "
            "you won't be told about. Switch between A and B while it plays; the position carries over. Mark "
            "every row, then press <b>Show my marks</b> and paste the line into the chat. Reveal only after that.")
    (OUT / "index.html").write_text(
        tpl.replace("__STORE__", json.dumps("ppl-draft:pad:v2"))
           .replace("__EYEBROW__", "RESON-8 · the pulse pad · spec §7, the ladder and the blind pairs")
           .replace("__TITLE__", "Pulse pad ladder")
           .replace("__LEDE__", lede)
           .replace("__ROWS__", json.dumps(page)).replace("__KEY__", json.dumps(key)))
    print(f"{len(rows)} rows: {OUT}/index.html")


if __name__ == "__main__":
    main()
