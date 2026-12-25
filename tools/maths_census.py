#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The maths census (docs/superpowers/specs/2026-12-17-cheap-maths-design.md §6): every maths call on the audio path of
rainysunday and waterdrum, by call site, rate and block, on the host; then ranked by calls x cost with the unit's bench.

  tools/maths_census.py run                              build the census host (tools/census_cc.sh), put the plain
                                                         host back, render both songs with each, require the mix dumps
                                                         byte for byte, write build/census/<song>.json
  tools/maths_census.py rank --bench build/hw_bench.json add the points (the bench's "m ..." rows), write
                                                         build/census/census.md

A site is a call's line (file:line, from its return address less one: atos), its caller and its context (the innermost
marker: a voice's render V, the kit's K, a hit H, a note-on N, the set-up P, the master M, the effects F; '-' none).
Calls the census counts inside another maths function are kept but marked nested and not ranked: the caller's bench row
already holds their cost. Host renders run with LOOM_LOAD=0 LOOM_WORK=1, as tools/mix_dumps.sh's."""
import argparse
import filecmp
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "census"
SONGS = ("rainy_sunday", "waterdrum")             # (their scores made by tools/demo_scores.py when the census runs)
MATHS = ("fm_exp2f fm_exp2_nf fm_expf fm_log2f fm_logf fm_powf fm_db2lin fm_tanhf fm_sinf fm_cosf fm_sin_pi fm_tanf "
         "fm_sin_turns fm_sqrtf fm_rsqrtf sy_exp2 sy_exp qsin qsin_x qsin4 qsin_x4 tanh_r exp2fx sin_turns tsin rsqrtf "
         "sqrtfx tanfx softclip mtof onepole_k fold_sin qsin_fold koi_sin").split()
MARKERS = {"engine_render": "B", "voice_render": "V", "drumline_render_mask": "K", "drumline_render": "K",
           "drumline_hit": "H", "synth_note_on": "N", "synth_prepare": "P", "master_process_core": "M",
           "fx_job_timed": "F"}
# each function's bench row (app/dsp/bench.c): its own, or the nearest one for a helper the bench does not include
ROW = {"fm_exp2f": "m exp2", "fm_exp2_nf": "m exp2", "fm_expf": "m exp", "fm_log2f": "m log2", "fm_logf": "m log2",
       "fm_powf": "m pow", "fm_db2lin": "m db2lin", "fm_tanhf": "m tanh", "fm_sinf": "m sin", "fm_cosf": "m cos",
       "fm_sin_pi": "m sin", "fm_tanf": "m tan", "fm_sin_turns": "m sin_turns", "fm_sqrtf": "m sqrt",
       "fm_rsqrtf": "m rsqrt", "sy_exp2": "m exp2", "sy_exp": "m exp", "qsin": "m qsin", "qsin_x": "m qsin",
       "qsin4": "m qsin4", "qsin_x4": "m qsin4", "tanh_r": "m div", "exp2fx": "m exp2", "sin_turns": "m sin_turns",
       "tsin": "m qsin", "rsqrtf": "m rsqrt", "sqrtfx": "m rsqrt", "tanfx": "m div", "softclip": "m div",
       "mtof": "m exp2", "onepole_k": "m exp2", "fold_sin": "m qsin", "qsin_fold": "m qsin", "koi_sin": "m qsin"}
H1_FILES = {"h1.c", "h1_dsp.h", "tide.c", "knot.c", "pip.c", "lava.c", "turbo.c", "koi.c", "urchin.c", "ink.c", "haunt.c",
            "orbit.c"}
OUTSIDE = 0xFFFFFFFF
TICKS_A_POINT = 24e6 / 44100.0 * 256 / 100       # 1 % of a 256-frame block in 24 MHz ticks: 1,393
TEXT_BASE = 0x100000000                           # the census binary's __TEXT, which nm prints and atos takes (-l)


def parse_records(data):
    """tests/host/census_rt.c's file: (blocks, [(block, fn, site, ctx, count)])"""
    if data[:4] != b"MCS1" or len(data) < 8 or (len(data) - 8) % 25:
        raise SystemExit("maths_census: not a whole census record file (a run cut short?)")
    nb, = struct.unpack_from("<I", data, 4)
    if not nb:
        raise SystemExit("maths_census: the record file counts no block (the run's exit hook never wrote it)")
    return nb, [struct.unpack_from("<IQQBI", data, o) for o in range(8, len(data) - 24, 25)]


def propose_rate(series, markers):
    """a block with 256 calls or more is one call a sample (APP_BLOCK frames); otherwise the rate whose marker's ratio to
    the site's calls is steadiest over the blocks: V a voice's render or K the kit's (a sample at 32 or more a render,
    else a chunk), H or N an event, P a stretch, M the master, F the effects or B the block (a sample at 64 or more)"""
    if series and max(series.values()) >= 256:
        return "sample"
    best = None
    for k in ("V", "K", "H", "N", "P", "M", "F", "B"):
        m = markers.get(k, {})
        if any(n and not m.get(b) for b, n in series.items()):
            continue                                     # calls in a block with no such marker: not this rate
        r = [series.get(b, 0) / c for b, c in m.items() if c]
        if not r or not any(r):
            continue
        mu = sum(r) / len(r)
        cv = math.sqrt(sum((x - mu) ** 2 for x in r) / len(r)) / mu
        if best is None or cv < best[0] - 1e-9:
            best = (cv, k, mu)
    if best is None:
        return "none"
    _, k, mu = best
    if k in ("V", "K"):
        return "sample" if mu >= 32 else "chunk"
    return {"H": "event", "N": "event", "P": "stretch"}.get(k, "sample" if mu >= 64 else "block")


def merge_rate(a, b):
    """one site's proposed rates on the two songs: one label when they agree, both when they do not"""
    if a is None or a == b:
        return b
    return a if b is None else f"{a} / {b}"


def aggregate(nblocks, records, kinds, symbolize):
    """records to sites. kinds: {address: (name, kind)}; symbolize: [address] -> {address: (function, "file:line")}"""
    sites = sorted({s for _, f, s, _, _ in records if f in kinds})
    names = symbolize(sorted({s - 1 for s in sites} | {f for f in kinds}))
    maths = {n for n, k in kinds.values() if k == "m"}
    markers = {}
    per = {}
    outside = 0
    for b, f, s, ctx, n in records:
        if f not in kinds:
            continue
        name, k = kinds[f]
        if b == OUTSIDE:
            outside += n if k == "m" else 0
            continue
        if k != "m":
            markers.setdefault(k, {})
            markers[k][b] = markers[k].get(b, 0) + n
            continue
        caller, line = names.get(s - 1, ("?", "?"))
        fn_file = names.get(f, ("?", "?"))[1].split(":")[0]
        key = (name, fn_file, line, caller, chr(ctx))
        per.setdefault(key, {})
        per[key][b] = per[key].get(b, 0) + n
    markers["B"] = {b: 1 for b in range(nblocks)}
    load = {}
    for (name, _, _, caller, _), bl in per.items():
        if caller not in maths:
            for b, n in bl.items():
                load[b] = load.get(b, 0) + n
    k = max(1, math.ceil(nblocks / 100))
    heavy = sorted(load, key=lambda b: (-load[b], b))[:k]
    tot = {m: sum(v.values()) for m, v in markers.items()}
    out = []
    for (name, fn_file, line, caller, ctx), bl in per.items():
        calls = sum(bl.values())
        out.append({"fn": name, "fn_file": fn_file, "site": line, "caller": caller, "ctx": ctx, "calls": calls,
                    "mean": calls / nblocks, "max": max(bl.values()), "heavy": sum(bl.get(b, 0) for b in heavy) / k,
                    "nested": caller in maths, "rate": propose_rate(bl, markers),
                    "ratios": {m: calls / (nblocks * 256 if m == "B" else t) for m, t in tot.items() if t}})
    out.sort(key=lambda r: -r["heavy"])
    return out, {"blocks": nblocks, "outside": outside, "markers": tot, "heavy_blocks": heavy}


def points(site, bench):
    """(mean, heavy) points a block: calls x (the function's row - copy) / 1,393 ticks"""
    rows = {r["name"]: r["ticks"] for r in bench["rows"]}
    row = ROW.get(site["fn"])
    if row not in rows or "copy" not in rows:
        raise SystemExit(f"maths_census: the bench has no '{row}' or 'copy' row (the maths bench, an XY_BENCH=4 build's hw_bench.json?)")
    t = rows[row] - rows["copy"]
    return site["mean"] * t / TICKS_A_POINT, site["heavy"] * t / TICKS_A_POINT


def atos(binary):
    pat = re.compile(r"^(\S+) \(in [^)]*\) \(([^)]+)\)$")

    def sym(addrs):
        r = {}
        for i in range(0, len(addrs), 2000):
            part = addrs[i:i + 2000]
            got = subprocess.run(["atos", "-o", str(binary), "-l", hex(TEXT_BASE), *map(hex, part)], check=True,
                                 capture_output=True, text=True).stdout.splitlines()
            if len(got) != len(part):
                raise SystemExit(f"maths_census: atos gave {len(got)} lines for {len(part)} addresses")
            for a, ln in zip(part, got):
                m = pat.match(ln.strip())
                r[a] = (m.group(1), m.group(2)) if m else (ln.split(" ")[0], "?")
        return r
    return sym


def nm_kinds(binary):
    kinds = {}
    for ln in subprocess.run(["nm", str(binary)], check=True, capture_output=True, text=True).stdout.splitlines():
        p = ln.split()
        if len(p) != 3 or p[1] not in "tT":
            continue
        n = p[2][1:]
        if n in MATHS:
            kinds[int(p[0], 16)] = (n, "m")
        elif n in MARKERS:
            kinds[int(p[0], 16)] = (n, MARKERS[n])
    found = {n for n, _ in kinds.values()}
    for n in MARKERS:
        if n not in found:
            raise SystemExit(f"maths_census: no marker {n} in the census binary")
    dsp = "".join(p.read_text() for p in (ROOT / "app" / "dsp").rglob("*.[ch]")) + (ROOT / "base/include/fastmath.h").read_text()
    for n in MATHS:
        if n not in found:
            if not re.search(r"\b%s\b" % n, dsp):
                raise SystemExit(f"maths_census: {n} is in MATHS but nowhere in app/dsp: update the list")
            print(f"maths_census: {n}: no symbol (folded away or unused on the host)")
    return kinds


def sh(cmd, env=None):
    subprocess.run(cmd, cwd=ROOT, check=True, env={**os.environ, **(env or {})})


def run(_a):
    OUT.mkdir(parents=True, exist_ok=True)
    host = ROOT / "build/app/host/reson8_host"
    census = OUT / "reson8_host_census"
    shutil.rmtree(ROOT / "build/app/host", ignore_errors=True)
    sh(["sh", "tools/build.sh", "--host"], {"CC": str(ROOT / "tools/census_cc.sh")})
    shutil.copy2(host, census)
    shutil.rmtree(OUT / "reson8_host_census.dSYM", ignore_errors=True)
    shutil.copytree(ROOT / "build/app/host/reson8_host.dSYM", OUT / "reson8_host_census.dSYM")
    shutil.rmtree(ROOT / "build/app/host", ignore_errors=True)
    sh(["sh", "tools/build.sh", "--host"])                    # the plain host back
    kinds = nm_kinds(census)
    (OUT / "fns.txt").write_text("".join(f"{a:x} {k}\n" for a, (_, k) in sorted(kinds.items())))
    import demo_scores                                       # (tools/: here when run; the census test never makes one)
    for song, xy in zip(SONGS, map(str, demo_scores.make(SONGS))):
        d = OUT / song
        shutil.rmtree(d, ignore_errors=True)
        for tag, binary, extra in (("census", census, {"CENSUS_FNS": str(OUT / "fns.txt"),
                                                       "CENSUS_OUT": str(d / "census.rec")}), ("plain", host, {})):
            (d / tag).mkdir(parents=True)
            with open(d / tag / "log.txt", "w") as log:
                subprocess.run([str(binary), xy, str(d / tag)], cwd=ROOT, check=True, stdout=log, stderr=log,
                               env={**os.environ, "LOOM_LOAD": "0", "LOOM_WORK": "1",
                                    "LOOM_MIX_DUMP": str(d / f"{tag}.f32"), **extra})
            for w in (d / tag).glob("*.wav"):
                w.unlink()
        if not filecmp.cmp(d / "census.f32", d / "plain.f32", shallow=False):
            raise SystemExit(f"maths_census: {song}: the census binary's mix dump differs from the plain host's")
        nb, recs = parse_records((d / "census.rec").read_bytes())
        sites, meta = aggregate(nb, recs, kinds, atos(census))
        (OUT / f"{song}.json").write_text(json.dumps({"song": song, **meta, "sites": sites}, indent=1))
        print(f"maths_census: {song}: {nb} blocks, {len(sites)} sites, hits {meta['markers'].get('H', 0)}, "
              f"note-ons {meta['markers'].get('N', 0)}; the dumps byte for byte")


def subsystem(site):
    """a site's file, h1's instruments and helpers together"""
    f = site.split(":")[0]
    return "h1" if f in H1_FILES else f


def rank(a):
    bench = json.loads(Path(a.bench).read_text())
    songs = {s: json.loads((OUT / f"{s}.json").read_text()) for s in SONGS}
    rows = {}
    for s, d in songs.items():
        for x in d["sites"]:
            if x["nested"]:
                continue
            key = (x["fn"], x["fn_file"], x["site"], x["caller"], x["ctx"])
            r = rows.setdefault(key, {"fn": x["fn"], "site": x["site"], "caller": x["caller"], "ctx": x["ctx"],
                                      "rate": None})
            r["rate"] = merge_rate(r["rate"], x["rate"])
            r[s] = (x["mean"], x["heavy"], *points(x, bench))
    zero = (0.0, 0.0, 0.0, 0.0)
    order = sorted(rows.values(), key=lambda r: -max(r.get(s, zero)[3] for s in SONGS))
    L = ["# The maths census", "", f"Bench: {bench.get('label', '')} {bench.get('when', '')}. Points a block (1 % of "
         "256 frames). Mean over every block; heavy: the 1 % of blocks with the most maths calls. r rainysunday, "
         "w waterdrum.", "", "## Sites", "",
         "| fn | site | caller | rate | ctx | calls r mean/heavy | calls w mean/heavy | pts r mean/heavy | pts w mean/heavy |",
         "|---|---|---|---|---|---:|---:|---:|---:|"]
    rest = [0.0] * 4
    for r in order:
        rr, ww = r.get("rainy_sunday", zero), r.get("waterdrum", zero)
        if max(rr[3], ww[3]) < 0.05:
            rest = [rest[0] + rr[2], rest[1] + rr[3], rest[2] + ww[2], rest[3] + ww[3]]
            continue
        L.append(f"| `{r['fn']}` | {r['site']} | `{r['caller']}` | {r['rate']} | {r['ctx']} | {rr[0]:.1f} / {rr[1]:.1f} "
                 f"| {ww[0]:.1f} / {ww[1]:.1f} | {rr[2]:.2f} / {rr[3]:.2f} | {ww[2]:.2f} / {ww[3]:.2f} |")
    L.append(f"| the rest | | | | | | | {rest[0]:.2f} / {rest[1]:.2f} | {rest[2]:.2f} / {rest[3]:.2f} |")
    for title, keyf in (("By function", lambda r: r["fn"]), ("By subsystem", lambda r: subsystem(r["site"]))):
        g = {}
        for r in rows.values():
            t = g.setdefault(keyf(r), [0.0] * 4)
            for i, s in enumerate(SONGS):
                v = r.get(s, zero)
                t[2 * i] += v[2]
                t[2 * i + 1] += v[3]
        L += ["", f"## {title}", "", "| | pts r mean/heavy | pts w mean/heavy |", "|---|---:|---:|"]
        for name, t in sorted(g.items(), key=lambda kv: -max(kv[1][1], kv[1][3])):
            L.append(f"| `{name}` | {t[0]:.2f} / {t[1]:.2f} | {t[2]:.2f} / {t[3]:.2f} |")
    (OUT / "census.md").write_text("\n".join(L) + "\n")
    print(OUT / "census.md")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("run")
    r = sub.add_parser("rank")
    r.add_argument("--bench", default=str(ROOT / "build" / "hw_bench.json"))
    a = ap.parse_args()
    {"run": run, "rank": rank}[a.cmd](a)


if __name__ == "__main__":
    main()
