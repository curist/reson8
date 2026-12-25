# SPDX-License-Identifier: MPL-2.0
"""What a listening round is made of — one loudness a pair, the WAVs, the key and the page — and nothing about any
particular engine (the rounds: tools/fe_ladder.py, tools/chip_ladder.py).

A round plays two renders of one gesture as A and B in a random order, one A = B control among the rows, and the
listener marks the page without knowing which side is whose; key.json says which (not to be opened before the marks
are in). The page is tools/pad_ladder.html with its placeholders filled.
    pair()       one gain a pair, padded to a common length, peaks at -1 dBFS
    save()       a mono array as 16-bit stereo (the same sample in both channels)
    check_row()  the row a listener will hear, verified before a page is written
    page()       listen/NN-A|B.wav, key.json and index.html
"""
import json, random, sys, wave
from pathlib import Path
import numpy as np

R = Path(__file__).resolve().parents[1]
SR = 44100


def rd_float_wav(p):
    b = Path(p).read_bytes()
    i = b.find(b"data")
    n = int.from_bytes(b[i + 4:i + 8], "little")
    return np.frombuffer(b[i + 8:i + 8 + n], dtype="<f4").reshape(-1, 2).mean(axis=1).astype(float)


def lvl(a):
    """the sounding-frame RMS: 2048-sample frames, 1024 hop, the mean of them (tools/pad_ladder.py's)"""
    fr = [np.mean(a[i:i + 2048] ** 2) for i in range(0, max(len(a) - 2048, 1), 1024)]
    return float(np.sqrt(np.mean(fr)))


def save(p, a):
    """mono in, stereo out: the same sample in both channels (a mono array written as interleaved would halve it)"""
    p.parent.mkdir(parents=True, exist_ok=True)
    st = (np.clip(np.stack([a, a], axis=1), -1.0, 1.0) * 32767).astype("<i2")
    with wave.open(str(p), "wb") as w:
        w.setnchannels(2), w.setsampwidth(2), w.setframerate(SR)
        w.writeframes(st.tobytes())


def pair(a, b):
    """one gain a pair: the quieter raised to the louder's sounding-frame RMS, peaks at -1 dBFS.

    The two sides end where their own release ends, so the shorter is padded with silence rather than cut: a
    phrase with a gap in it, or a side that rings on, must still play whole. The match is the sounding-frame RMS
    over the padded pair, so a side that rings on is heard as the louder one it is."""
    n = max(len(a), len(b))
    a = np.pad(a, (0, n - len(a)))
    b = np.pad(b, (0, n - len(b)))
    g = lvl(a) / max(lvl(b), 1e-12)                       # b * g is a's loudness
    if g < 1.0:
        a = a / g
    else:
        b = b * g
    s = 0.891 / max(np.abs(a).max(), np.abs(b).max(), 1e-12)
    return a * s, b * s, (g if g >= 1.0 else 1.0 / g)      # (the third: the match as a factor off 1.0)


def check_row(r, x, y, tags):
    """the row a listener will hear: two files, both sounding, at one loudness, peaks at -1 dBFS"""
    for side, s in (("A", x), ("B", y)):
        if len(s) <= 2048:
            sys.exit(f"round_page: {tags}: {side} is {len(s)} frames")
        if not np.isfinite(s).all():
            sys.exit(f"round_page: {tags}: {side} holds a non-finite sample")
        if lvl(s) == 0.0:
            sys.exit(f"round_page: {tags}: {side} is silent")
    if r["gain"] > 100.0:
        sys.exit(f"round_page: {tags}: the loudness match needs {r['gain']:.0f}x, over 40 dB")
    if abs(20 * np.log10(lvl(r["a"]) / max(lvl(r["b"]), 1e-12))) > 0.5:
        sys.exit(f"round_page: {tags}: the pair is not level matched")
    peak = max(np.abs(r["a"]).max(), np.abs(r["b"]).max())
    if not 0.85 < peak < 0.9:
        sys.exit(f"round_page: {tags}: peaks at {20 * np.log10(peak):.1f} dBFS, not -1")


def control_row(src):
    """the page's A = B row, built and asserted: one row's own render twice, at the page's own level.

    A round's control is the only measure of how often a difference is marked where there is none, so it is built
    in one place and `--check` builds it too (a gate must exercise what the page prints)."""
    ca, cb, cg = pair(src["a"], src["a"])
    if not (np.array_equal(ca, cb) and cg == 1.0):
        sys.exit("round_page: the control row is not one render twice")
    return {"code": None, "section": src["section"], "question": src["question"],
            "A": src["A"], "B": src["A"], "a": ca, "b": cb, "gain": cg}


def page(spec):
    """one page: listen/NN-A|B.wav, key.json and index.html, the pairs in a random order and one A = B control.

    spec: {"out": Path, "store": "ppl-draft:<round>:v2" (the page's own marks draft key), "title", "eyebrow",
           "lede", "rows": [{"section", "question", "A", "B", "a": mono, "b": mono}], "rng": "<seed>"}"""
    out = Path(spec["out"])
    built = list(spec["rows"])
    built.append(control_row(built[0]))            # one A = B a page: a real row's own render, twice
    rng = random.Random(spec["rng"])
    order = list(range(len(built)))
    rng.shuffle(order)
    key, pg = {}, []
    for code, k in enumerate(order):
        c = f"{code:02d}"
        r = dict(built[k])
        a, b, la, lb = r.pop("a"), r.pop("b"), r.pop("A"), r.pop("B")
        if rng.random() < 0.5:
            la, a, lb, b = lb, b, la, a
        save(out / "listen" / f"{c}-A.wav", a)
        save(out / "listen" / f"{c}-B.wav", b)
        key[c] = {"section": r["section"], "question": r["question"], "A": la, "B": lb}
        pg.append({"code": c, "question": r["question"], "section": r["section"]})
    (out / "listen").mkdir(parents=True, exist_ok=True)
    json.dump(key, open(out / "key.json", "w"), indent=1)
    tpl = (R / "tools/pad_ladder.html").read_text()
    (out / "index.html").write_text(
        tpl.replace("__STORE__", json.dumps(spec["store"]))
           .replace("__EYEBROW__", spec["eyebrow"]).replace("__TITLE__", spec["title"])
           .replace("__LEDE__", spec["lede"])
           .replace("__ROWS__", json.dumps(pg)).replace("__KEY__", json.dumps(key)))
    print(f"{out.name}: {len(pg)} rows (one a control) → {out}/index.html")
