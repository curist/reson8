#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""MOD's targets, walked (spec §7, S10): every kind a lane can take a knob of -- a synth track (T2, on each engine), a
kit (T1), a MIDI track (T3), FX 1 with a delay, FX 2 with a plate, the master with a chorus -- and every parameter of it.

1. The rules (the host's `modtargets T`: mod_target_ok and the page mod_locate finds a target on): every exclusion of
   upstream's and of S9 / S10 is refused (a choice, a player's knob, the bend, knit's fine; a kit's sends and voice LFO;
   a MIDI track's knobs but its eight CCs; the master's effect, pump source and accent; COND, THROW and WEAVE whole), and
   every target taken is on a page mod_pages offers, so LEARN and the ADD LANE list agree -- but the SEL list's own rows
   (LIST_ONLY: an effect's extras, Master Out's list), which LEARN reaches from the list and no page's knob shows.
2. The destination: each target taken gets a lane of one step at its lo, then its hi, through the playing path (modlane,
   modval, a bar): it arrives where the engine keeps it -- liveT.P for a synth, eparT.P for a kit and an FX track, mlive
   for the master, a CC out for a MIDI track's eight.
3. The reader: for the synth, kit and FX kinds the two values, a note sounding, render different audio (compared as
   tests/kitslots.py compares, after the first hit). A target whose effect waits for a state one bar cannot give is in
   WAIVED with its reason; a target taken, not waived and silent fails ("mod_target_ok takes P on KIND but nothing reads
   it"), and an entry of WAIVED or LIST_ONLY that no longer applies fails, as lint_band_reads.py's lists do.
  tests/host/mod_targets_test.py [HOST [DIR]]   (default: build/app/host/reson8_host, build/tests/mod_targets)"""
import array
import concurrent.futures
import math
import os
import re
import subprocess
import sys
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HOST = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build/app/host/reson8_host")
DIR = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "build/tests/mod_targets")
os.makedirs(DIR, exist_ok=True)


def tp_ids():
    """synth.h's TP_* and DP_* ids by name (the enums read as the compiler reads them)"""
    src = re.sub(r"/\*.*?\*/|//[^\n]*", " ", open(os.path.join(ROOT, "app/dsp/synth.h")).read(), flags=re.S)
    ids = {"DPX_N": 4}
    for body in re.findall(r"enum\s*\{([^}]*)\}", src):
        names = [x.strip() for x in body.split(",") if x.strip()]
        if not any(n.split("=")[0].strip() in ("TP_ENGINE", "DP_MODEL") for n in names):
            continue
        v = -1
        for n in names:
            k, _, e = n.partition("=")
            v = eval(e, {}, dict(ids)) if e.strip() else v + 1
            ids[k.strip()] = v
    return ids


T = tp_ids()
NTP, NDRUM = T["NTP"], 11
ME = dict(zip(("ME_TGT", "ME_A", "ME_D", "ME_S", "ME_R", "ME_AMT", "ME_LOOP", "ME_N"), range(8)))   # (synth.h's enum, after TP_*)
assert T["TP_ME0"] + 2 * ME["ME_N"] == T["TP_DFE0"], "synth.h's mod envelope ids moved: read them again"
assert T["TP_DFE0"] + 22 == T["TP_S1MODE"] and T["TP_S1MODE"] + 6 == NTP, "synth.h's drum filter envelope ids or Insert 1's six moved: read them again"
T.update(ME)
assert T["DPX_N"] == 4 and T["TP_DRUMX0"] == T["TP_DRUM0"] + NDRUM * T["DP_N"], "synth.h's kit ids moved: read them again"
MIDI_KNOBS = {T["TP_E1"] + k for k in range(4)} | {T["TP_X1"] + k for k in range(4)}
sys.path.insert(0, os.path.join(ROOT, "tools"))
import csrc  # noqa: E402
PAGES = re.sub(r"\s", "", re.search(r"enum \{ (P_ARRANGE,.*?), NPAGES \}", csrc.unit(os.path.join(ROOT, "app/pages/pages.c")),
                                    re.S).group(1)).split(",")
P_ENV2 = PAGES.index("P_ENV2")                        # (pages.c's enum: ENV's third page, a kit's Filter Env)
MS_CTYPE, MS_PUMP_BY, MS_PUMP_ACC = 4, 12, 14         # (fx.h MS_*: the master's effect, pump source, accent)

# the kinds: a setup each (a track, its sound, what sounds while a lane plays on it), the track the lane is on. A knob
# that shapes another one's work is set where that one would be idle (the LFO's depth for its rate, the filter
# envelope's reach for its times, a key's filter and decay for its cutoff and hold, osc 2 for the pulse's detune and ring,
# the scan envelope for its times, the index's fall for PM's floor, the sustains for the decays and releases, a mod envelope's own knob on the cutoff: menv_set), so its
# reader is heard in one bar
NOTES = ["notes 2 1 1 3 100 C3", "notes 2 1 5 3 100 G3", "notes 2 1 9 3 100 E3", "notes 2 1 13 3 100 C4"]
SYNTH = ["param 2 ltype wave", "param 2 ldest filter", "param 2 lx cutoff", "param 2 lamt 110", "param 2 lspeed 60",
         "param 2 ftype lp24", "param 2 cut 60", "param 2 fenv 110", "param 2 s 70", "param 2 r 60", "param 2 fs 90", "param 2 ctype drive", "param 2 camt 90", "param 2 i2ef chorus",
         "param 2 i2mix 90"]
ENGINE = {"pm": ["param 2 e4 20"], "pulse": ["param 2 x1 37"], "frames": ["param 2 x1 110"]}
KIT = ["knob 1 engine kit", "param 1 ctype drive", "param 1 camt 90", "param 1 i2ef chorus", "param 1 i2mix 90"] + [
    f"param 1 d{k}.{n} {v}" for k in range(1, NDRUM + 1) for n, v in (("ftype", 1), ("cut", 70), ("decay", 40), ("volume", 127), ("fenv", 110))]
KEY_SET = {8: ["param 1 d9.k2 0"]}                    # (the shaker's return: a second grain over a first one gone short)


def menv_set(p):
    """a mod envelope's own knob, under test: that envelope on the cutoff, reaching far, a decay to a held level, so its
    attack, decay, sustain, release, amount and loop each read in one bar (the other envelope off)"""
    e = (p - T["TP_ME0"]) // T["ME_N"] if T["TP_ME0"] <= p < T["TP_DFE0"] else None
    if e is None:
        return []
    loop = (p - T["TP_ME0"]) % T["ME_N"] == T["ME_LOOP"]  # (the loop's cycle: tenths of a second, so a bar holds several)
    return [f"param 2 m{e + 1}tgt 10", f"param 2 m{e + 1}amt 127", f"param 2 m{e + 1}d {70 if loop else 30}",
            f"param 2 m{e + 1}s {20 if loop else 50}"] + [f"param 2 m{e + 1}a 60"] * loop


def kit_hits(p):
    """the keys a kit's lane run hits: a key's own target, that key alone (heard apart from ten others); the rest, all"""
    d = p - T["TP_DRUM0"] if T["TP_DRUM0"] <= p < T["TP_DRUMX0"] else None
    key = d // T["DP_N"] if d is not None else (p - T["TP_DRUMX0"]) // 4 if T["TP_DRUMX0"] <= p < T["TP_O2FINE"] else None
    return ["hits 1 1 %d %s" % (k + 1, "".join("x" if s in (k, (k + 5) % 16, (k + 10) % 16) else "." for s in range(16)))
            for k in range(NDRUM) if key is None or k == key] + (KEY_SET.get(key, []) if key is not None else [])
ENGINES = ("hybrid", "pm", "pulse", "lofi", "frames", "h1")
KINDS = {f"synth/{e}": ("synth", 2, [f"knob 2 engine {e}"] + SYNTH + ENGINE.get(e, []) + NOTES) for e in ENGINES}
KINDS.update({
    "kit": ("kit", 1, KIT),
    "midi": ("midi", 3, ["knob 3 engine midi"] + [f"param 3 {T['TP_A'] + k if k < 4 else T['TP_FA'] + k - 4} {20 + k}"
                                                  for k in range(8)]),
    "fx1": ("fx1", 11, ["param 11 engine delay", "param 2 send1 127", "param 12 engine plate"] + NOTES),
    "fx2": ("fx2", 12, ["param 12 engine plate", "param 2 send2 127"] + NOTES),
    "mst": ("mst", "mst", ["mst color chorus", "mst cmix 64"] + NOTES),
})
AUDIO = ("synth", "kit", "fx1", "fx2")                # (the kinds whose reader is heard)

# taken, on no page's knob: the SEL list's rows, which LEARN takes from the list (cc_hand) and ADD LANE does not offer.
# An entry is (family, parameter): it must be taken and found on no page in every kind of the family it names
LIST_ONLY = {
    ("synth", T["TP_I2X1"]): "Insert 2's extra (the chorus's width): its SEL list's row",
    ("kit", T["TP_I2X1"]): "Insert 2's extra (the chorus's width): its SEL list's row",
    ("fx1", T["TP_E2"]): "the delay's fine: an extra, the slot page's SEL row (slot_id SL_X1)",
    ("fx2", T["TP_E4"]): "the plate's damp: an extra, the slot page's SEL row (slot_id SL_X2)",
    ("fx1", T["TP_I2X3"]): "the delay's wobble: an extra, the slot page's SEL row (slot_id SL_X3; spec 2026-12-18)",
    ("fx1", T["TP_I2X4"]): "the delay's smear: an extra, the slot page's SEL row (slot_id SL_X4; spec 2026-12-18)",
    ("mst", 13): "Master Out's release: its SEL list's row (MS_PUMP_REL)",
    ("mst", 15): "Master Out's level: its SEL list's row (MS_LEVEL)",
    ("mst", 17): "Master FX's first extra (the chorus's width): its SEL row",
    ("mst", 18): "Master FX's second extra: taken by upstream's rule (every MS_* but the three); the test's chorus has one "
                 "extra, so no SEL row shows it (an effect with a second extra has one)",
    ("mst", 19): "Master FX's third extra: taken by upstream's rule; no SEL row with the chorus",
    ("mst", 20): "Master FX's fourth extra: taken by upstream's rule; no SEL row with the chorus",
}
for _e in (0, 1):                                     # (the mod envelopes' SEL rows: sustain and loop, no page knob)
    for _f, _n in (("ME_S", "sustain"), ("ME_LOOP", "loop")):
        LIST_ONLY[("synth", T["TP_ME0"] + _e * T["ME_N"] + T[_f])] = f"Mod Env {_e + 1}'s {_n}: its SEL list's row (list_menv)"
# taken, and read, but not in one bar from a lane's first step: (kind or family, parameter) -> why
WAIVED = {}


def run(name, lines):
    path = os.path.join(DIR, name + ".xy")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    # (close_fds=False: Python starts it with posix_spawn, not a fork of this process -- 1,052 of them; its pipes are
    # opened not inheritable, so a run started beside another never holds that one's)
    r = subprocess.run([HOST, path, DIR], capture_output=True, text=True, close_fds=False)
    return r.returncode, r.stdout


def targets(kind):
    fam, trk, setup = KINDS[kind]
    rc, out = run(f"mt_{kind.replace('/', '_')}", ["wait 300", "load 0", "bandnew keys", "bpm 120", *setup, f"modtargets {trk}"])
    if rc:
        sys.exit(f"FAIL modtargets {kind}: {out[-400:]}")
    rows = {}
    for ln in out.splitlines():
        f = ln.split(" ", 10)
        if f[0] == "mt":
            rows[int(f[1])] = dict(ok=int(f[2]), place=int(f[3]), page=int(f[4]), knob=int(f[5]), lo=int(f[6]),
                                   hi=int(f[7]), names=int(f[8]), key=f[9], name=f[10] if len(f) > 10 else "")
    return rows


def lane_run(kind, p, key, v):
    fam, trk, setup = KINDS[kind]
    tg = "mst" if trk == "mst" else str(trk)
    name = f"ln_{kind.replace('/', '_')}_{p}_{v}"
    if fam == "synth":
        want = [f"expect live{trk}.{p} {v}"]
    elif fam in ("kit", "fx1", "fx2"):
        want = [f"expect epar{trk}.{p} {v}"]
    elif fam == "mst":
        want = [f"expect mlive.{key} {v}"]
    else:                                             # (a MIDI track's knob k: CC 20 + k on its channel, 3)
        k = (p - T["TP_E1"]) if p < T["TP_X1"] else 4 + p - T["TP_X1"]
        want = ["expect_out USB B2 %02X %02X" % (20 + k, v)]
    L = ["wait 300", "load 0", "bandnew keys", "bpm 120", *setup, *(kit_hits(p) if fam == "kit" else []), *(menv_set(p) if fam == "synth" else []), "modpat 1 16", f"modlane 1 {tg} {key} step",
         f"modval 1 {tg} {key} 1 {v}", "scenemod 1 1", "wait 200"]
    L += [f"wav {name}.wav"] if fam in AUDIO else ["out"]
    L += ["tap PLAY", "wait 700", *want, "wait 1300", "tap PLAY", "wait 300"] + (["wavstop"] if fam in AUDIO else [])
    rc, out = run(name, L)
    arrived = rc == 0 and "FAIL" not in out
    snd = None
    if fam in AUDIO and os.path.exists(os.path.join(DIR, name + ".wav")):
        w = wave.open(os.path.join(DIR, name + ".wav"))
        x = array.array("h", w.readframes(w.getnframes()))
        k = next((i for i in range(len(x)) if abs(x[i]) > 2), None)
        snd = x[(k & ~1) + 2 * 4410:] if k is not None else array.array("h")   # (from 0.1 s after the first hit)
    return arrived, out, snd


def off(a, b):                                        # how far a is from b, dB (under b's level): tests/kitslots.py's
    n = min(len(a), len(b))
    if a[:n] == b[:n]:
        return -math.inf
    a, b = a[:n], b[:n]                               # (sum((a-b)^2) as a^2 + b^2 - 2ab: whole numbers, exactly the
    e = math.sumprod(b, b)                            # same, summed in C -- a loop in Python was 8 s of the test's 13)
    d = math.sumprod(a, a) + e - 2 * math.sumprod(a, b)
    return 10 * math.log10((d + 1e-3) / (e + 1e-3))


fails, checks = [], 0


def check(what, ok):
    global checks
    checks += 1
    if not ok:
        fails.append(what)


def in_family(key, kind):
    return key[0] == kind or key[0] == KINDS[kind][0]


# 1. the rules
seen = {}
for kind in KINDS:
    fam = KINDS[kind][0]
    rows = seen[kind] = targets(kind)
    ok = {p for p, r in rows.items() if r["ok"]}
    if fam == "mst":
        for p in (MS_CTYPE, MS_PUMP_BY, MS_PUMP_ACC):
            check(f"{kind}: the master's {rows[p]['key']} refused", p not in ok)
    else:
        refuse = {T[n] for n in ("TP_ENGINE", "TP_FTYPE", "TP_LTYPE", "TP_CTYPE", "TP_I2EF", "TP_CHAN", "TP_BRAIN",
                                 "TP_BEND", "TP_O2FINE", "TP_FXMODE", "TP_I2MODE", "TP_S1MODE")}
        players = set(range(T["TP_PLAYER"], T["TP_AP4"] + 1)) | {T["TP_RUP"]}   # (a synth track's player and its settings
        if fam != "synth":                            #  are lane targets, the sequencer's: seq.c s_pp, LOOM f062895f)
            refuse |= players
        if fam == "kit":
            refuse |= {T["TP_SEND1"], T["TP_SEND2"]} | set(range(T["TP_LTYPE"], T["TP_LX2"] + 1))
            refuse |= {T["TP_DRUM0"] + s * T["DP_N"] + d for s in range(NDRUM) for d in (T["DP_MODEL"], T["DP_FTYPE"])}
            refuse |= set(range(T["TP_A"], T["TP_R"] + 1))   # (the Kit env's: no page shows them on a kit now)
        else:
            refuse |= set(range(T["TP_DRUM0"], T["TP_O2FINE"]))   # (a kit key's, on a track that is no kit)
            refuse |= set(range(T["TP_DFE0"], T["TP_S1MODE"]))   # (a kit key's filter envelope, as well)
        if fam == "midi":
            refuse |= set(range(NTP)) - MIDI_KNOBS
        refuse |= {T["TP_ME0"] + e * T["ME_N"] + T["ME_TGT"] for e in (0, 1)}   # (a mod envelope's target: a ramp walks it)
        if fam != "synth":                            # (the mod envelopes run on a synth voice alone)
            refuse |= set(range(T["TP_ME0"], T["TP_DFE0"]))
        refuse |= {p for p, r in rows.items() if r["names"]} - players   # (every PK_NAMES knob: a ramp walks a choice)
        for p in sorted(refuse & ok):
            check(f"{kind}: mod_target_ok takes {p} ({rows[p]['name']}), an exclusion", False)
        if fam == "midi":
            check(f"{kind}: the eight CC knobs taken", MIDI_KNOBS <= ok)
        if fam == "kit":                              # (each drum's filter envelope: taken, on the Filter Env page)
            for p in range(T["TP_DFE0"], T["TP_S1MODE"]):
                check(f"{kind}: {p} ({rows[p]['name']}) taken on the Filter Env page ({P_ENV2}): ok {rows[p]['ok']}, "
                      f"page {rows[p]['page']}", p in ok and rows[p]["page"] == P_ENV2)
    for p in sorted(ok):
        r, lo = rows[p], (fam, p) in LIST_ONLY
        if r["page"] < 0 and not lo:
            check(f"{kind}: {p} ({r['name']}) taken but on no page mod_pages offers (mod_locate -1)", False)
        if r["page"] >= 0 and lo:
            check(f"{kind}: LIST_ONLY's {p} no longer applies: {r['name']} is on page {r['page']}", False)
    for key in LIST_ONLY:
        if key[0] == fam and key[1] not in ok:
            check(f"{kind}: LIST_ONLY's {key[1]} no longer applies: refused", False)
for trk in (9, 10, 13):                               # COND, THROW, WEAVE: no targets at all
    rc, out = run(f"mt_aux{trk}", ["wait 300", "bandnew keys", f"modtargets {trk}"])
    taken = [ln for ln in out.splitlines() if ln.startswith("mt ") and ln.split()[2] == "1"]
    check(f"track {trk}: no target taken ({len(taken)})", rc == 0 and not taken)
# the phaser's STYLE and SYNC (landing 6, spec §3): named extras, a choice a ramp would walk (and every step fade or
# re-ask), so no lane's target -- on Insert 2 (its X2, X3) and on a send (the Insert 2 bytes an FX track leaves free:
# pages/slots.c slot_id). Its FEEDBACK (X1, a send's E4) a share, taken; the gate's SMOOTH and SWING in the same bytes, taken
MS_CX1, MS_CX2, MS_CX3 = 17, 18, 19                   # (fx.h MS_*: Master FX's first three extras)
T.update(MS_CX1=MS_CX1, MS_CX2=MS_CX2, MS_CX3=MS_CX3)
for setup, trk, named, share in ((["param 2 i2ef phaser", "param 2 i2mix 90"], 2, ("TP_I2X2", "TP_I2X3"), "TP_I2X1"),
                                 (["param 11 engine phaser"], 11, ("TP_I2X2", "TP_I2X3"), "TP_E4"),
                                 (["mst color phaser", "mst cmix 64"], "mst", ("MS_CX2", "MS_CX3"), "MS_CX1"),
                                 (["param 2 i2ef gate", "param 2 i2mix 90"], 2, (), "TP_I2X2"),
                                 (["mst color gate", "mst cmix 64"], "mst", (), "MS_CX2")):
    rc, out = run(f"mt_named_{trk}_{setup[0].split()[-1]}", ["wait 300", "bandnew keys", *setup, f"modtargets {trk}"])
    ok = {int(ln.split()[1]) for ln in out.splitlines() if ln.startswith("mt ") and ln.split()[2] == "1"}
    gate = setup[0].split()[-1] == "gate"
    check(f"{setup[0]}: {', '.join(named) or 'nothing'} refused, {share} taken",
          rc == 0 and not ok & {T[n] for n in named} and T[share] in ok and
          (not gate or T["MS_CX3" if trk == "mst" else "TP_I2X3"] in ok))

# every name fits its buffers (pages/mod_lanes.c MOD_NAME, its end counted): the kinds above, and a kit's keys on each
# drum model, whose knobs name themselves (key 9, the shaker: no key's name is longer)
NAME = int(re.search(r"#define MOD_NAME (\d+)", open(os.path.join(ROOT, "app/pages/mod_lanes.c")).read()).group(1))
rc, out = run("mt_names", ["wait 300", "bandnew keys", "knob 1 engine kit"] +
              [x for m in range(21) if m != 10 for x in (f"param 1 d9.model {m}", "modtargets 1")])   # (10: a hole)
names = {ln.split(" ", 10)[10] for ln in out.splitlines() if ln.startswith("mt ")}
check("the kit's names on every model read", rc == 0 and {"T1 shaker mod decay", "T1 shaker crush", "T1 shaker swell"} <= names)
names |= {r["name"] for rows in seen.values() for r in rows.values()}
long = max(names, key=len)
check(f"a lane's name past MOD_NAME's {NAME}: {long} ({len(long)} and its end)", len(long) < NAME)

# 2 and 3: each target taken, a lane at its lo and at its hi
jobs = {}
with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
    for kind, rows in seen.items():
        for p, r in rows.items():
            if r["ok"]:
                for v in (r["lo"], r["hi"]):
                    jobs[(kind, p, v)] = ex.submit(lane_run, kind, p, r["key"], v)
    done = {k: f.result() for k, f in jobs.items()}
silent = {}
for kind, rows in seen.items():
    fam = KINDS[kind][0]
    for p, r in rows.items():
        if not r["ok"]:
            continue
        a, b = done[(kind, p, r["lo"])], done[(kind, p, r["hi"])]
        for v, (arr, out, _) in ((r["lo"], a), (r["hi"], b)):
            if not arr:
                fl = [ln for ln in out.splitlines() if "FAIL" in ln][:1]
                check(f"{kind}: a lane on {p} ({r['name']}) at {v} did not arrive: {fl or out[-200:]}", False)
        if fam not in AUDIO:
            continue
        d = off(a[2], b[2]) if a[2] and b[2] else 0.0 if a[2] or b[2] else -math.inf   # (one silent, one not: heard)
        heard = d > -60
        silent[(kind, p)] = not heard
        waived = any(in_family(k, kind) and k[1] == p for k in WAIVED)
        if not heard and not waived:
            check(f"mod_target_ok takes {p} ({r['name']}) on {kind} but nothing reads it ({d:.1f} dB apart)", False)
        else:
            check("", True)
for key, why in WAIVED.items():
    kinds = [k for k in seen if in_family(key, k) and (k, key[1]) in silent]
    if not kinds or not all(silent[(k, key[1])] for k in kinds):
        check(f"WAIVED {key} no longer applies ({why}): " + (", ".join(k for k in kinds if not silent[(k, key[1])])
                                                            or "not taken"), False)
n = sum(1 for rows in seen.values() for r in rows.values() if r["ok"])
for f in fails:
    print("  FAIL", f)
print(f"mod_targets: {len(seen)} kinds, {n} targets taken, {len(jobs)} lane runs, {checks} checks, {len(fails)} failed")
sys.exit(1 if fails else 0)
