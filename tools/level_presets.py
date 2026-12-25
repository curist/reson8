#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The factory presets' loudness, and the volume that puts them all on one level.

Loudness: ITU-R BS.1770 integrated, gated (the measure sloop-fm1's tools/level_presets.py levels its table by,
ported here). The renders are the ones tools/render_presets.sh --roles writes: each preset played as its role is
used, through FX I, FX II and the master, at the volume the recipe gives it.

The volume solves in closed form, because LOOM's gain goes as the square of the volume (app/dsp/synth.c, vg =
... * vol * vol): v = v0 * 10 ** (need / 40). One pass lands within about half a dB; run it again after a
re-render (each pass re-renders, so the master's limiting is measured rather than assumed) until nothing moves.

  uv run --with numpy --with scipy python tools/level_presets.py build/presets-roles DIR [options]
  --target dB     the integrated loudness to land on; default: the room's own, by role (see below)
  --per-role      target each role at ITS room's median, not one flat number for every role. A held pad and a stab
                  phrase measure very differently in program loudness over a fixed phrase (the room's pads sit near
                  -35 LUFS and its stabs near -48), so one flat target would make the levelled pads 4 dB quiet and
                  the levelled stabs 9 dB loud against the presets they are compared with. Flat: one number.
  --only ENGINE   level only this engine's presets (repeatable); the rest stay as they are
  --names a;b;c   level only these presets (by their table name, lower case as the recipe writes them)
  --apply         rewrite the volume in tools/presets/<engine>.py for what is levelled
  --write FILE    the table as text, one line a preset (name, engine, role, volume, LUFS, the volume for the target)
"""
import json
import re
import statistics
import struct
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np
from scipy.signal import lfilter

ROOT = Path(__file__).resolve().parents[1]
FS = 44100


def lufs(x):
    """ITU-R BS.1770 integrated, gated: sloop-fm1 tools/level_presets.py's, as it is"""
    b1 = [1.53512485958697, -2.69169618940638, 1.19839281085285]
    a1 = [1, -1.69065929318241, 0.73248077421585]
    b2, a2 = [1, -2, 1], [1, -1.99004745483398, 0.99007225036621]
    k = lfilter(b2, a2, lfilter(b1, a1, x)) ** 2
    w, h = int(0.4 * FS), int(0.1 * FS)
    bl = np.array([k[i:i + w].mean() for i in range(0, len(k) - w, h)])
    bl = bl[bl > 1e-7]
    if not len(bl):
        return None
    g = bl[10 * np.log10(bl) - 0.691 > -70]
    rel = 10 * np.log10(g.mean()) - 0.691 - 10
    g = g[10 * np.log10(g) - 0.691 > rel]
    return float(10 * np.log10(g.mean()) - 0.691)


def loudness_of(path):
    with wave.open(str(path), "rb") as w:
        n, ch = w.getnframes(), w.getnchannels()
        a = np.frombuffer(w.readframes(n), dtype="<i2").astype(np.float64) / 32768.0
    a = a.reshape(-1, ch).mean(axis=1)          # (the mono sum, as sloop's measure takes it)
    return lufs(a)


def presets():
    out = subprocess.run([sys.executable, str(ROOT / "tools/gen_presets.py"), "--json"],
                         capture_output=True, text=True, check=True).stdout
    return json.loads(out)


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    opts = {}
    i = 0
    while i < len(argv):
        if argv[i].startswith("--"):
            key = argv[i][2:]
            if key in ("apply", "per-role"):            # (flags without a value)
                opts[key] = True
                i += 1
            elif key in ("only", "write", "target"):     # (repeatable flags collect in lists)
                opts.setdefault(key, []).append(argv[i + 1])
                i += 2
            else:
                opts[key] = argv[i + 1]
                i += 2
        else:
            i += 1
    if not args:
        raise SystemExit(__doc__)
    d = ROOT / args[0]
    allp = presets()
    only = set(opts.get("only") or [])
    names = set((opts.get("names") or "").split(";")) - {""}

    rows = []
    for k, p in enumerate(allp):
        tag = f"{k + 1:02d}-{p['engine']}-{p['name'].replace(' ', '_')}"
        wav = d / f"{tag}.wav"
        if not wav.exists():
            continue
        L = loudness_of(wav)
        # (what gets levelled: an engine, names, or both — anything either picks)
        picked = (not only and not names) or p["engine"] in only or p["name"] in names
        rows.append(dict(i=k, tag=tag, name=p["name"], engine=p["engine"], role=p["role"],
                         volume=p["volume"], lufs=L, picked=picked))

    room = [r["lufs"] for r in rows if not r["picked"] and r["lufs"] is not None]
    per_role = "per-role" in opts
    rooms = {}
    for r in rows:
        if not r["picked"] and r["lufs"] is not None:
            rooms.setdefault(r["role"], []).append(r["lufs"])
    role_target = {k: statistics.median(v) for k, v in rooms.items() if v}
    if not room:                                     # (nothing left over: every preset is being levelled)
        room = [r["lufs"] for r in rows if r["lufs"] is not None]
    flat = float(opts["target"][0]) if "target" in opts else statistics.median(room)
    target = flat
    for r in rows:
        if r["lufs"] is None:
            r["need"] = r["want"] = None
            continue
        t = role_target.get(r["role"], flat) if per_role else flat
        r["need"] = t - r["lufs"]
        r["want"] = max(1, min(127, int(round(r["volume"] * 10 ** (r["need"] / 40.0)))))

    levelled = [r for r in rows if r["picked"]]
    print(f"{len(rows)} presets measured; target " +
          ("each role's own room median" if per_role else f"{flat:.2f} LUFS") +
          f" (the {len(room)} presets not being levelled); {len(levelled)} to level")
    if per_role:
        print("  " + "  ".join(f"{k} {v:.2f}" for k, v in sorted(role_target.items())))
    for r in sorted(levelled, key=lambda r: (r["need"] if r["need"] is not None else 0)):
        if r["lufs"] is None:
            print(f"  {r['tag']:34s} silent")
            continue
        pin = " CLAMPED" if r["want"] in (1, 127) and abs(r["need"]) > 0.5 else ""
        print(f"  {r['tag']:34s} {r['lufs']:7.2f} LUFS  need {r['need']:+6.2f} dB  volume "
              f"{r['volume']:3d} -> {r['want']:3d}{pin}")
    if "write" in opts:
        lines = [f"target {target:.2f} LUFS"] + [
            (f"{r['tag']}\t{r['name']}\t{r['engine']}\t{r['role']}\t{r['volume']}\tsilent\t\t"
             if r["lufs"] is None else
             f"{r['tag']}\t{r['name']}\t{r['engine']}\t{r['role']}\t{r['volume']}\t{r['lufs']:.2f}\t"
             f"{r['need']:+.2f}\t{r['want']}") for r in rows]
        Path(opts["write"][0]).write_text("\n".join(lines) + "\n")
    if "apply" in opts:
        apply(levelled, allp)
    return 0


def apply(levelled, allp):
    """the volumes into the recipes: cz's VOL list, and volume= inside each P() of the others"""
    by_engine = {}
    for r in levelled:
        by_engine.setdefault(r["engine"], []).append(r)
    for engine, items in by_engine.items():
        path = ROOT / "tools/presets" / f"{engine}.py"
        text = path.read_text()
        if engine == "cz":                              # one list, VOL[k] in the tone's order
            order = [p for p in allp if p["engine"] == "cz"]
            idx = {p["name"]: i for i, p in enumerate(order)}
            m = re.search(r"^VOL = \[(.*?)\]", text, re.M | re.S)
            vol = [int(v) for v in m.group(1).replace("\n", " ").split(",")]
            for r in items:
                vol[idx[r["name"]]] = r["want"]
            text = text[:m.start()] + "VOL = [" + ", ".join(str(v) for v in vol) + "]" + text[m.end():]
        else:
            for r in items:
                m = re.search(r'P\("' + re.escape(r["name"]) + r'"', text)
                if not m:
                    print(f"  (no P(\"{r['name']}\") in {path.name})")
                    continue
                end = text.find("\nP(", m.end())
                block = text[m.start():end if end > 0 else len(text)]
                new = re.sub(r"volume=(\d+)", f"volume={r['want']}", block, count=1)
                text = text[:m.start()] + new + (text[end:] if end > 0 else "")
        path.write_text(text)
        print(f"  {path.name}: {len(items)} volumes written")


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
