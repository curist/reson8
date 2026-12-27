#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""LOOM-8's profiler on an attached FM-1: where the audio render's time goes, stage by stage (app/samples.c SB_PROF,
app/engine.h PR_*, app/dsp/synth.h synth_prof), as shares of the render's budget (the time its frames last).

  tools/perf_read.py [--every S] [--for S] [--port NAME]
                                                a line every S seconds (1.0) for S seconds (forever): the stages'
                                                shares since the last line, the slowest block's, each engine's

As a module (tools/demos/device_load.py): snap(port) the running totals, diff(a, b) the shares between two snaps.
The clock is the 24 MHz timer; a stage's share = its time / (frames / 44.1 kHz). synth0 is the first core's voices,
synth1 the second core's job (in parallel: the two cores' sum is not the load), wait what the first core waited for
the second; the load (all) is the first core's: seq + synth0 + drum + prep + wait + mix + fx1 + fx2 + master + out.
Needs mido + python-rtmidi."""
import argparse
import os
import sys
import time

HDR = [0x7D, 0x46, 0x4C]
CMD = 26
STAGES = ["seq", "synth0", "synth1", "drum", "fx1", "master", "wait", "fx2", "prep", "mix", "out", "all", "subs", "note", "six", "step", "sub", "comp", "locks", "notes", "fire", "drain", "fxj", "bta"]
ENGINES = ["midi", "kit", "hybrid", "pm", "pulse", "lofi", "vox", "frames", "h1"]   # (synth.h EG_*, in number order)
TICK_HZ = 24e6
SR = 44100.0
# (lite: 0, acid's 303s' switches once; heal_cyc: engine.c eng_heal_cyc, the slowest heal since the start in 24 MHz
# ticks, a maximum, not a total; over_run: engine.c eng_guard_run_max, the longest run of over-budget blocks since
# the last read with the reset bit, which clears it, so each resetting snap holds the interval since the previous one;
# trims: synth.c synth_load_trims, the release tails the guard trimmed, a running total)
TRAIL = ["load", "voices", "cap", "lite", "guard", "drops", "steals", "heals", "trips", "heal_cyc", "over_run", "trims"]


def _named(name, names):
    """the ports among names that name names: make info's rule (base/tools/fm1ports.py find: part of a name, any case),
    with one stricter step — an exact match is taken alone when it is the only one, so a name that is a port's whole name
    does not also count the ports merely holding it. Two or more left is not one port, and not provable"""
    m = [n for n in names if name.lower() in (n or "").lower()]
    exact = [n for n in m if (n or "").lower() == name.lower()]
    return exact if len(exact) == 1 else m


class Port:
    """a pair of mido ports (the FM-1's): anything with .out and .inp will do. name: the pair to take, named as make
    info's PORT names it (part of a port's name, any case), and it must name exactly one input and exactly one output —
    each counted on its own side, before either port is opened: two units on one Mac, or a name that only part of an
    output holds, would otherwise let a tool read the wrong one and report its figures. An empty name is refused rather
    than read as "any"; no name at all keeps the old behaviour (the first LOOM/FM-1 pair)"""

    def __init__(self, name=None):
        import mido
        if name is not None:
            if not name.strip():
                sys.exit("perf_read: --port is empty; name the FM-1's port as make info's PORT does, or leave "
                         "--port out")
            ins, outs = _named(name, mido.get_input_names()), _named(name, mido.get_output_names())
            if len(ins) != 1 or len(outs) != 1:
                sys.exit(f"perf_read: --port {name!r} names {len(ins)} input(s) and {len(outs)} output(s); it must "
                         "name exactly one of each (make info's PORT)")
            self.inp = mido.open_input(ins[0])
            self.out = mido.open_output(outs[0])
            return
        outs = [n for n in mido.get_output_names() if "LOOM" in n or "FM-1" in n]
        ins = [n for n in mido.get_input_names() if "LOOM" in n or "FM-1" in n]
        if not outs or not ins:
            sys.exit("perf_read: no FM-1 on USB-MIDI")
        self.out = mido.open_output(outs[0])
        self.inp = mido.open_input(ins[0])


def ask(port, part, timeout=1.0, args=()):
    import mido
    for _ in range(3):
        port.out.send(mido.Message("sysex", data=HDR + [CMD, part] + list(args)))
        t0 = time.time()
        while time.time() - t0 < timeout:
            for m in port.inp.iter_pending():
                if m.type == "sysex" and list(m.data[:4]) == HDR + [CMD]:
                    d = list(m.data[4:])
                    if d[0] != (part & 63):
                        continue
                    n = d[1]
                    return [sum(d[2 + 5 * i + j] << (7 * j) for j in range(5)) & 0xFFFFFFFF for i in range(n)]
            time.sleep(0.002)
    raise TimeoutError("perf_read: no PROF reply")


def engine_profile(words):
    """PROF part 1, two rows of NENGINE + 1 followed by three slowest-voice words."""
    width = (len(words) - 3) // 2
    return [words[:width], words[width:2 * width]], words[2 * width:]


def split_part0(a, trail=None):
    """PROF part 0's words: the clock and frames, the stages, the slowest block's stages, then the trail. The length
    must be exact: a reply of another stage count read with this STAGES lands every later field shifted (a probe build
    of 37 stages read by a 24-stage perf_read reported a slowest block of 183,879 %), and a few stages fewer would fit
    inside a shorter trail's room. An older firmware whose trail stops short is read only when its trail's length is
    declared: trail=, or PERF_READ_TRAIL in the environment (the fields it lacks are then absent)"""
    n = len(STAGES)
    if trail is None:
        trail = int(os.environ.get("PERF_READ_TRAIL", len(TRAIL)))
    if not 0 <= trail <= len(TRAIL) or len(a) != 2 + 2 * n + trail:
        raise ValueError(f"perf_read: the FM-1's PROF reply has {len(a)} values, not 2 + 2 x {n} STAGES + {trail} of "
                         f"TRAIL: the firmware and this tools/perf_read.py's STAGES are not from one build (run the "
                         f"tools of the checkout that built it; an older firmware's shorter trail: PERF_READ_TRAIL=k)")
    s = {"t": a[0], "frames": a[1], "stage": dict(zip(STAGES, a[2:2 + n])), "worst": dict(zip(STAGES, a[2 + n:2 + 2 * n]))}
    s.update(dict(zip(TRAIL, a[2 + 2 * n:])))
    return s


def snap(port, reset_worst=True):
    """the running totals: {'t', 'frames', 'stage': {..}, 'worst': {..}, 'load'.., 'eng': [2][16], 'drum': [8]}"""
    tr = ask(port, 3)                        # (first: the reset below lets the next block overwrite it)
    try:
        vb = ask(port, 4)                    # the slowest block's voices (a firmware without it: none)
    except TimeoutError:
        vb = None
    try:
        tl = ask(port, 5)                    # the slowest block's timeline (rated-320 engine.h TL_*)
    except TimeoutError:
        tl = None
    insw = ask(port, 11)                     # the insert probe's slowest block (before its reset; no values without it)
    flat = [x for w in tr for x in (w & 0xFFFF, w >> 16)]
    s = split_part0(ask(port, 0 | (64 if reset_worst else 0)))
    e = ask(port, 1 | (64 if reset_worst else 0))
    s["eng"], s["vworst"] = engine_profile(e)
    s["drum"] = ask(port, 2)
    s["trace"] = [flat[i:i + 8] for i in range(0, len(flat), 8)]
    s["vblk"] = vb
    s["tl"] = tl
    s["insw"] = insw
    s["ins"] = ask(port, 10)                 # (its running totals: diff's "ins" is their share)
    s["wall"] = time.time()
    return s


def _n(v):
    return "n/a" if v is None else v


def ins_rows(w, budget):
    """an insert probe's words (synth.h synth_insprof) as {T1: [Insert 1, Insert 2, post, began, core], .., FX1, FX2}, % of
    budget; began and core only say something of the slowest block"""
    pc = lambda t: round(100.0 * t / budget, 3)
    n = (len(w) - 2) // 4
    out = {f"T{t + 1}": [pc(w[4 * t]), pc(w[4 * t + 1]), pc(w[4 * t + 2]), pc(w[4 * t + 3] >> 1), w[4 * t + 3] & 1]
           for t in range(n)}
    return {**out, "FX1": pc(w[4 * n]), "FX2": pc(w[4 * n + 1])}


def diff(a, b):
    """the shares (%) between two snaps: stages, the slowest block's stages (b's, since a), engines (both halves) and
    drum tracks; 'subs' as stretches a block"""
    fr = (b["frames"] - a["frames"]) & 0xFFFFFFFF
    if fr == 0:
        return None
    budget = fr / SR * TICK_HZ
    pct = lambda d: 100.0 * (d & 0xFFFFFFFF) / budget
    out = {"frames": fr, "stage": {}, "worst": {}, "eng0": {}, "eng1": {}, "drum": []}
    for k in STAGES:
        d = (b["stage"][k] - a["stage"][k]) & 0xFFFFFFFF
        out["stage"][k] = d / (fr / 256.0) if k == "subs" else pct(d)
    wb = 256 / SR * TICK_HZ                  # the worst block: one 256-frame block's budget
    for k in STAGES:
        out["worst"][k] = b["worst"][k] if k == "subs" else 100.0 * b["worst"][k] / wb
    for h in (0, 1):
        names = ENGINES[:len(b["eng"][h]) - 1] + ["chunk"]
        for i, k in enumerate(names):
            v = pct(b["eng"][h][i] - a["eng"][h][i])
            if v >= 0.05:
                out["eng%d" % h][k] = v
    out["drum"] = [pct(b["drum"][i] - a["drum"][i]) for i in range(len(b["drum"]))]
    if a.get("ins") and b.get("ins"):        # an XY_INSPROF=1 build
        out["ins"] = ins_rows([y - x & 0xFFFFFFFF for x, y in zip(a["ins"], b["ins"])], budget)
        out["insw"] = ins_rows(b["insw"], wb)
    for k in TRAIL:
        out[k] = b.get(k)   # (an older build's shorter reply: absent, None)
    out["trace"] = b.get("trace")
    out["vblk"] = b.get("vblk")
    out["tl"] = b.get("tl")
    vw = b.get("vworst") or [0, 0, 0]
    out["vworst"] = (100.0 * vw[0] / wb, ENGINES[vw[1]] if vw[1] < len(ENGINES) else "?", vw[2])
    return out


VP_BUCKETS = ["eng", "sub", "loop", "chunk-fresh", "chunk-held"]   # (synth.h VP_*: a probe build's split, part 7)


def vprof_split(a, b, frames, engines=None):
    """the probe's split between two part-7 replies over FRAMES: {engine: {bucket: % of one core, both cores summed}},
    the engines with any time; pure (the tests feed it numbers)"""
    nb = len(VP_BUCKETS)
    if engines is None:
        engines = len(b) // (2 * nb)
    budget = frames / SR * TICK_HZ
    out = {}
    for e in range(engines):
        row = {}
        for k in range(nb):
            d = sum((b[(c * engines + e) * nb + k] - a[(c * engines + e) * nb + k]) & 0xFFFFFFFF for c in (0, 1))
            row[VP_BUCKETS[k]] = 100.0 * d / budget
        if any(v > 0.0 for v in row.values()):
            out[ENGINES[e]] = row
    return out


def vprof(port, secs=10.0):
    """(a probe build, XY_VPROF=1) the split over SECS, as vprof_split; None from a build without the probe"""
    a = ask(port, 7)
    if not a:
        return None
    f0 = ask(port, 0)[1]
    time.sleep(secs)
    b = ask(port, 7)
    f1 = ask(port, 0)[1]
    fr = (f1 - f0) & 0xFFFFFFFF
    return vprof_split(a, b, fr) if fr else None


def vprof_text(split):
    """one line: each engine's buckets, % of one core"""
    return " | ".join(e + " " + " ".join(f"{k} {v:.2f}" for k, v in row.items()) for e, row in split.items())


def vp_mask(port, m):
    """(a probe build) the savings whose bit is set in M turned off (synth.h synth_vp_mask), 0: all on"""
    ask(port, 8, args=[m & 127])


def vblk_text(vb):
    """the slowest block's voices: each sounding one's time (% of the block), engine, * started there, the core
    (0 / 1); the voices each core took in the first stretch and the last (engine.c render_sub: the cores share
    them out as they go), whether core 1 joined late (from the effects' job), and the block's stretches"""
    if not vb or len(vb) < 17:
        return ""
    parts, sums = [], [0.0, 0.0]
    for i, w in enumerate(vb[:16]):
        info = w >> 16 & 0xFF
        if not info & 128:
            continue
        t = (w & 0xFFFF) / 10.0
        core = 1 if info & 64 else 0
        sums[core] += t
        eng = ENGINES[info & 31] if (info & 31) < len(ENGINES) else "?"
        parts.append(f"v{i} {eng}{'*' if info & 32 else ''} c{core} {t:.1f}")
    x = vb[16]
    took = f"first stretch: core 1 took {x & 255}, core 0 {x >> 8 & 255}{' (core 1 late)' if x >> 16 & 128 else ''}"
    if len(vb) > 17:                         # the last stretch's
        y = vb[17]
        took += f"; last: core 1 {y & 255}, core 0 {y >> 8 & 255}{' (late)' if y >> 16 & 128 else ''}"
    if len(vb) > 18 and vb[18]:              # the tail pool's slots
        for c in (0, 1):
            t = (vb[18] >> 16 * c & 0xFFFF) / 10.0
            sums[c] += t
            if t:
                parts.append(f"tails c{c} {t:.1f}")
    return (f"{took}, {x >> 24} stretches; voices c0 {sums[0]:.1f} % c1 {sums[1]:.1f} %: " + ", ".join(parts))


TL_HEAD, TL_W = 8, 16                         # (engine.h: TL_NS FXB BTA BTB END KP LAE MF; a stretch's words)


def tl_text(tl):
    """the slowest block's timeline (engine.c tl_cur), in % of a 256-frame block from its start: each recorded stretch
    (the first two and the block's last): start, queue published, core 1's job (c1 a-b), core 0's voices (c0 a-b), the
    join, the leftovers' end, the master on core 1 (m a-b); the queue's items (kit among them), what each core took
    (core 1's kit), the leftovers, core 1 late from the effects, the shared track's voices (the one track both cores
    rendered, at their meeting point: "shared k (other core j)", k core 1's, j core 0's, its given-back voices among
    them; engine.c's N2 bits 24-29, synth_held -- printed only when both cores held some, as eng_shared_trk counts). Then the effects' end (Part 2: TL_FXB is the first stretch's due done, not the whole job -- the remainder runs inside the stretch's c1 span and fxj), the encode on core 1, the end"""
    if not tl or len(tl) < TL_HEAD + TL_W:
        return ""
    bud = 256 / SR * TICK_HZ
    pc = lambda t: f"{100.0 * t / bud:.1f}" if t else "-"
    ns = tl[0] >> 16
    out = []
    for s in range((len(tl) - TL_HEAD) // TL_W):
        w = tl[TL_HEAD + s * TL_W:TL_HEAD + (s + 1) * TL_W]
        if not w[0] and not w[10]:
            continue
        n1, n2 = w[10], w[11]
        sa, pub, c1a, c1b, v0a, v0b, j, lf, ma, mb = w[:10]
        pa, pb, pcc, e = w[12:16]
        gap = (c1b - v0b) if c1b and v0b else 0
        out.append(f"s{s if s < 2 else 'last'} {n1 & 511}fr: at {pc(sa)} prep perf {pc(pa)} synth {pc(pb)} "
                   f"order {pc(pcc)} pub {pc(pub)} c1 {pc(c1a)}-{pc(c1b)} "
                   f"c0 {pc(v0a)}-{pc(v0b)} join {pc(j)} left {pc(lf)}"
                   + f" end {pc(e)}" + (f" m {pc(ma)}-{pc(mb)}" if ma else "")
                   + f" | q {n1 >> 9 & 127} (kit {n1 >> 16 & 127}) c1 {n1 >> 24} (kit {n2 >> 16 & 255}) c0 {n2 & 255}"
                   f" left {n2 >> 8 & 127}{' LATE' if n1 >> 23 & 1 else ''}{'' if n2 >> 15 & 1 else ' ONE-CORE'}"
                   + (f" shared {n2 >> 24 & 7} (other core {n2 >> 27 & 7})" if n2 >> 24 & 7 and n2 >> 27 & 7 else "")
                   + f" | c1 ends {100.0 * gap / bud:+.1f} vs c0")
    return (f"{ns} stretches; fx end {pc(tl[1])}, bta {pc(tl[2])}-{pc(tl[3])}, last kit post {pc(tl[5])}, "
            f"look-ahead end {pc(tl[6])}, master joined {pc(tl[7])}, end {pc(tl[4])}\n    "
            + "\n    ".join(out))


def trace_text(tr):
    """the blocks up to the slowest (all synth0 synth1 seq drum note in %, stretches, voices)"""
    return " ; ".join("%d=%d/%d/%d/%d/%d/%d s%d v%d" % (i, r[0] // 10, r[1] // 10, r[2] // 10, r[3] // 10, r[4] // 10,
                                                      r[5] // 10, r[6], r[7]) for i, r in enumerate(tr))


def line(d):
    st = d["stage"]
    w = d["worst"]
    eng = {}
    for h in ("eng0", "eng1"):
        for k, v in d[h].items():
            eng[k] = eng.get(k, 0.0) + v
    s = " ".join(f"{k} {st[k]:.1f}" for k in STAGES if k != "subs") + f" subs/blk {st['subs']:.1f}"
    s += f" | worst all {w['all']:.0f}: " + " ".join(f"{k} {w[k]:.0f}" for k in STAGES if k not in ("all", "subs") and w[k] >= 1)
    s += f" subs {w['subs']}"
    s += " | eng " + " ".join(f"{k} {v:.1f}" for k, v in sorted(eng.items(), key=lambda kv: -kv[1]))
    dr = [f"T{i + 1} {v:.1f}" for i, v in enumerate(d["drum"]) if v >= 0.05]
    if dr:
        s += " | drums " + " ".join(dr)
    s += " | slowest voice %.0f %% (%s, %d frames)" % d["vworst"]
    s += f" | load {d['load']} voices {d['voices']}/{d['cap']} lite {d['lite']} guard {d['guard']} drops {d['drops']} steals {d.get('steals', 0)} heals {_n(d.get('heals'))} trips {_n(d.get('trips'))}"
    s += f" heal_cyc {_n(d.get('heal_cyc'))}"
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--every", type=float, default=1.0)
    ap.add_argument("--for", dest="secs", type=float, default=0.0)
    ap.add_argument("--port", default=None, metavar="NAME", help="the FM-1's port, as make info's PORT names it")
    a = ap.parse_args()
    p = Port(a.port)
    prev = snap(p)
    t0 = time.time()
    while not a.secs or time.time() - t0 < a.secs:
        time.sleep(a.every)
        cur = snap(p)
        d = diff(prev, cur)
        if d:
            print(line(d), flush=True)
        prev = cur


if __name__ == "__main__":
    main()
