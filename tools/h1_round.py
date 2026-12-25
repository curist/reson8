# SPDX-License-Identifier: MPL-2.0
"""The h1 engine's two listening rounds (the h1 plan's Task 1b and Task 5), each a page of A/B pairs in a random order
with one A = B control (tools/round_page.py; key.json is not to be opened before the marks are in):

  sine      h1's sine, its 2,049-float table (tsin) against our quick polynomial (synth.c sin_q: a parabola with
            Blinn's correction, harmonics under -60 dB, no memory) — every algorithm of TIDE and KNOT, sixteen rows,
            both sides h1's own unchanged code through its own envelope (tools/h1_phrase.c), so the sine is the only
            difference. KNOT is the real test: its bells are a few pure sines, and the polynomial's harmonics become
            faint extra partials. Accepted (no difference heard, or the polynomial kept), the plan's Task 1b replaces
            tsin and the 8 KB table goes.
  tide-fit  TIDE as h1 plays it (its own code, its own filter, envelope and gain: tools/h1_phrase.c) against TIDE on
            our voice path (tools/render_par.sh: the factory preset of that algorithm, or moon's bytes with X2 set
            where the preset gate kept none) — every algorithm, eight rows. The marks decide per algorithm: kept,
            retuned (the presets' values), or flagged for a shared-layer change. --algos NAME,NAME plays those
            algorithms alone (build/h1-tide-fit-<names>/): eclipse,aurora is the round of their presets (lp+bp,
            the wave LFO on the cutoff: docs/superpowers/plans/2026-11-25-lpbp-filter-and-one-sine.md Task 4).

  lava-fit  LAVA as h1 plays it against LAVA on our voice path, all nine algorithms in a lower register.

  turbo-fit TURBO as h1 plays it against TURBO on our voice path: the preset of each algorithm (cruise, arcade, else
            `turbo <algo>`), or TURBO's defaults with X2 set where the preset gate kept none (BRASS) — eight rows at
            120 BPM, SLAP an octave down (a bass), each row at its preset's sounding register on both sides.
  turbo-seed  LEAD: h1's own against itself with another seed for the notes' r1 and r2 (LEAD's pulse width starts
            where r2 puts it), and that second h1 against ours — whether turbo-attack's remaining difference is the draw.
  turbo-width LEAD: what its starting pulse width does — h1's as drawn against every note starting thin (r2 0.75:
            width 0.12), thin against square (r2 0: 0.5), and h1's as drawn against ours again (turbo-fit's row).
  turbo-attack  LEAD and SLAP, whose attack the owner heard clearer in h1's (turbo-fit, 2026-11-26): h1's against
            ours with the amp attack at 0 (the nearest our envelope comes to h1's linear 2 ms ramp), and ours at the
            preset's 10 against ours at 0 — four rows.

  pip-fit   PIP as h1 plays it (its CRUNCH its own post on the mix) against PIP on our voice path: the preset
            `pip <algo>`, or pip pulse's bytes with X2 set for LEAP and DUO (X2 only: twins) — eight rows, the
            plan's Task 5 (docs/superpowers/plans/2026-11-25-h1-pip.md).

  ink       (the round INK's port was decided by, 2026-12-12) INK's eight algorithms as h1 plays them
            against the nearest sound RESON-8 shipped then: for each one, the factory preset whose dry render of the
            same phrase is nearest in the measure the twin rule uses (tools/preset_distance.py: the 24-band spectral
            shape plus the loudness curve). Its file is the gate's reference's now, so the page rebuilds from
            tests/host/h1_ref; the port is app/dsp/h1/ink.c.

  koi-fit   KOI as h1 plays it (its SINK its own post on the mix, after the envelope) against KOI on our voice path
            (SINK's water inside each voice, before our envelope): the preset tools/presets/h1.py kept for each
            algorithm, or KOI's defaults with X2 set where it kept none — eight rows at 120 BPM, each at its preset's
            sounding register on both sides (docs/superpowers/plans/2026-12-09-h1-koi.md Task 4).

Every row plays one phrase at velocity 127 (h1's velocity gain 1, its velocity low-pass open): three notes of 260 ms,
then a four-note chord held 1300 ms (the frames round's phrase). Nothing is installed; this builds pages.
  rotate    the 80 % line's rung 2: KNOT's sines (no WARP) and TIDE's sub and shimmer as rotations set once a block,
            against a sine computed every sample — KNOT's eight and TIDE's four that use them, both sides h1's own code
            with the gate's patches.
    uv run --no-project --with numpy python tools/h1_round.py sine|tide-fit [--algos NAME,NAME]|pip-fit|lava-fit|turbo-fit|turbo-attack|turbo-seed|turbo-width|koi-fit|rotate|ink
        (build/h1-sine/, -tide-fit/ or -tide-fit-<names>/, -rotate/)"""
import json, os, re, shutil, subprocess, sys, tempfile, wave
from pathlib import Path
import numpy as np

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / "tools"))
import round_page  # noqa: E402

CC = os.environ.get("CC", "cc")
PHRASE = ("0:60:127:260 300:64:127:260 600:67:127:260 "
          "900:60:127:1300 900:64:127:1300 900:67:127:1300 900:71:127:1300")
REF = R / "tests/host/h1_ref/h1"
TIDE_ALGO = ["moon", "sun", "eclipse", "aurora", "storm", "fog", "comet", "abyss"]
KNOT_ALGO = ["pure", "bell", "glass", "organ", "gong", "box", "chime", "void"]
KNOB0 = {0: (55, 25, 35, 30), 1: (35, 60, 12, 0), 2: (35, 20, 50, 0), 3: (35, 50, 0, 30),   # h1's def.knob0 (inst_tide.c,
         4: (45, 20, 55, 25), 5: (50, 30, 50, 8), 6: (20, 45, 8, 45), 7: (35, 30, 50, 10),   # .. inst_urchin.c, inst_ink.c,
         8: (35, 30, 20, 30), 9: (55, 30, 35, 15)}                                           # inst_haunt.c, inst_orbit.c)
INK_ALGO = ["brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch"]
# the instruments h1_phrase.c only holds with -DH1_PHRASE_EXTRA: unported, copied out of the pin for a round or a cost
# (TIDE .. ORBIT are the gate's reference, so they come from there)
EXTRA_SRC = ["inst_bonk.c", "inst_tilt.c"]
PIP_ALGO = ["pulse", "stairs", "pwm", "triad", "leap", "wave", "noise", "duo"]
LAVA_ALGO = ["molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover"]
TURBO_ALGO = ["cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night"]
KOI_ALGO = ["pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain"]
KOI_PRESET = ["handpan", "tongue drum", "kalimba", "marimba", "koi drops", "gamelan", "koi bowl", "koi rain"]
LAVA_PHRASE = ("0:48:127:260 300:52:127:260 600:55:127:260 "
               "900:48:127:1300 900:52:127:1300 900:55:127:1300 900:59:127:1300")
# the quick polynomial in h1's tsin's place: synth.c sin_q's curve on a phase in turns, any value
POLY = """static inline f32 tsin(f32 t)
{
    f32 x = t - (f32)ifloor(t + 0.5f), y = 8.0f * x - 16.0f * x * absf(x);
    return y + 0.225f * (y * absf(y) - y);
}"""


def build(out, poly, patches=(), extra=False):
    """tools/h1_phrase.c against h1's files: as copied, or a scratch copy with the polynomial for tsin (poly) and the
    gate's own patches (tests/host/h1_ref/patches/NAME.patch, in the order given) applied. extra: the two unported
    instruments (EXTRA_SRC) come out of the pin beside them, and the driver is built with H1_PHRASE_EXTRA"""
    src = REF.parent
    if poly or patches or extra:
        tmp = out.parent / (out.name + "-src")
        shutil.rmtree(tmp, ignore_errors=True)
        shutil.copytree(REF, tmp / "h1")
        if poly:
            dsp = (tmp / "h1/dsp.h").read_text()
            new = re.sub(r"static inline f32 tsin\(f32 t\)\n\{.*?\n\}", POLY, dsp, count=1, flags=re.S)
            if new == dsp:
                sys.exit("h1_round: tsin not found in dsp.h")
            (tmp / "h1/dsp.h").write_text(new)
        if extra:                               # (the unported instruments, byte for byte from the pin)
            h1 = Path(os.environ.get("H1", R.parent / "h1"))
            for f in EXTRA_SRC:
                subprocess.run(["git", "-C", str(h1), "show", f"c7734d9:core/{f}"], check=True,
                               stdout=(tmp / "h1" / f).open("wb"))
        for p in patches:
            subprocess.run(["patch", "-s", "-d", str(tmp), "-p1", "-i", str(R / f"tests/host/h1_ref/patches/{p}.patch")],
                           check=True)
        src = tmp
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([CC, "-std=gnu99", "-O2", "-ffp-contract=off", "-fno-fast-math", "-w", f"-I{src}",
                    f"-I{R / 'tests/host'}", *(["-DH1_PHRASE_EXTRA"] if extra else []), "-o", str(out),
                    str(R / "tools/h1_phrase.c"), str(src / "h1/inst_tide.c"), str(src / "h1/inst_knot.c"),
                    str(src / "h1/inst_pip.c"), str(src / "h1/inst_lava.c"), str(src / "h1/inst_turbo.c"),
                    str(src / "h1/inst_koi.c"), str(src / "h1/inst_urchin.c"), str(src / "h1/inst_ink.c"),
                    str(src / "h1/inst_haunt.c"), str(src / "h1/inst_orbit.c"),
                    *([str(src / "h1" / f) for f in EXTRA_SRC] if extra else []),
                    str(src / "h1/gfx.c")], check=True)
    return out


def h1_side(exe, inst, algo, phrase=PHRASE, seed=None, r2=None):
    k = [round(x * 127 / 100) for x in KNOB0[inst]]
    env = dict(os.environ)
    if seed is not None:
        env["H1_PHRASE_SEED"] = hex(seed)
    if r2 is not None:
        env["H1_PHRASE_R2"] = repr(r2)
    with tempfile.NamedTemporaryFile(suffix=".f32") as f:
        subprocess.run([str(exe), f.name, str(inst), str(algo), *map(str, k), phrase], check=True, env=env)
        return np.fromfile(f.name, dtype="<f4").astype(float)


def ours(preset, sets=(), phrase=PHRASE):
    with tempfile.NamedTemporaryFile(suffix=".f32") as f:
        r = subprocess.run([str(R / "tools/render_par.sh"), f.name, "--preset", preset, *sets, phrase],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"h1_round: render_par {preset}: {r.stderr.strip()}")
        return np.fromfile(f.name, dtype="<f4").astype(float)


def row(a_label, a, b_label, b, section, question):
    x, y, g = round_page.pair(a, b)
    r = {"section": section, "question": question, "A": a_label, "B": b_label, "a": x, "b": y, "gain": g}
    round_page.check_row(r, x, y, f"{a_label} / {b_label}")
    return r


def sine():
    out = R / "build/h1-sine"
    table, poly = out / "bin/h1_phrase_table", out / "bin/h1_phrase_poly"
    build(table, False)
    build(poly, True)
    rows = []
    for inst, names in ((0, TIDE_ALGO), (1, KNOT_ALGO)):
        for algo, name in enumerate(names):
            ins = "TIDE" if inst == 0 else "KNOT"
            rows.append(row(f"{ins} {name}, h1's table", h1_side(table, inst, algo),
                            f"{ins} {name}, the polynomial", h1_side(poly, inst, algo),
                            ins, f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-sine:v1", "rng": "h1-sine-2026-11-25",
                     "eyebrow": "h1 · the plan's Task 1b", "title": "One audio-rate sine",
                     "lede": "h1's own TIDE and KNOT, each algorithm on one phrase: its 8 KB sine table against our "
                             "quick polynomial (no table). Only the sine differs. Mark whether you hear a difference "
                             "and which you would keep.",
                     "rows": rows})


def rotate():
    out = R / "build/h1-rotate"
    base, rot = out / "bin/h1_phrase_poly", out / "bin/h1_phrase_rot"
    build(base, True, ("tide-filter",))
    build(rot, True, ("tide-filter", "knot-rotate", "tide-rotate"))
    rows = []
    for inst, algo, name in [(1, a, n) for a, n in enumerate(KNOT_ALGO)] + [(0, 0, "moon"), (0, 3, "aurora"),
                                                                            (0, 5, "fog"), (0, 7, "abyss")]:
        ins = "TIDE" if inst == 0 else "KNOT"
        rows.append(row(f"{ins} {name}, a sine a sample", h1_side(base, inst, algo),
                        f"{ins} {name}, the rotation", h1_side(rot, inst, algo), ins,
                        f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-rotate:v1", "rng": "h1-rotate-2026-11-25",
                     "eyebrow": "h1 · the 80 % line's rung 2", "title": "Sines by rotation",
                     "lede": "h1's KNOT (no WARP) and TIDE's sub and shimmer: each sine computed every sample against "
                             "a rotation set from its phase once a block (the cheaper way: KNOT's voice 36 % cheaper). "
                             "TIDE here has no filter (ours is the track's). Mark whether you hear a difference and "
                             "which you would keep.",
                     "rows": rows})


def tide_fit(algos=None):
    for a in algos or ():
        if a not in TIDE_ALGO:
            sys.exit(f"h1_round: --algos: no TIDE algorithm {a!r} ({', '.join(TIDE_ALGO)})")
    out = R / ("build/h1-tide-fit" + ("-" + "-".join(algos) if algos else ""))
    exe = out / "bin/h1_phrase"
    build(exe, False)
    shipped = {"moon", "sun", "storm", "comet", "abyss", "eclipse", "aurora"}   # tools/presets/h1.py (fog: none)
    rows = []
    for algo, name in enumerate(TIDE_ALGO):
        if algos and name not in algos:
            continue
        b = ours(name) if name in shipped else ours("moon", ("--set", f"x2={algo}"))
        label = f"ours, the preset {name}" if name in shipped else f"ours, moon's bytes on {name}"
        rows.append(row(f"h1's TIDE {name}", h1_side(exe, 0, algo), label, b, "TIDE",
                        f"{name}: different? which to keep?"))
    tag = "h1-tide-fit" + ("-" + "-".join(algos) if algos else "")
    round_page.page({"out": out, "store": f"ppl-draft:{tag}:v1", "rng": f"{tag}-2026-11-25",
                     "eyebrow": "h1 · the plan's Task 5", "title": "TIDE fits in",
                     "lede": "TIDE as h1 plays it (its own filter, envelope and gain) against TIDE on our voice path "
                             "(its filter now the track's: GLOW and HALO move our cutoff and resonance), each "
                             "algorithm on one phrase. Mark whether you hear a difference and which you would keep.",
                     "rows": rows})


def pip_fit():
    out = R / "build/h1-pip-fit"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    shipped = {"pulse", "stairs", "pwm", "triad", "wave", "noise"}   # tools/presets/h1.py (leap, duo: X2 only)
    rows = []
    for algo, name in enumerate(PIP_ALGO):
        b = ours(f"pip {name}") if name in shipped else ours("pip pulse", ("--set", f"x2={algo}"))
        label = f"ours, the preset pip {name}" if name in shipped else f"ours, pip pulse's bytes on {name}"
        rows.append(row(f"h1's PIP {name}", h1_side(exe, 2, algo), label, b, "PIP",
                        f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-pip-fit:v1", "rng": "h1-pip-fit-2026-11-25",
                     "eyebrow": "h1 · PIP's Task 5", "title": "PIP fits in",
                     "lede": "PIP as h1 plays it (its own envelope, gain and CRUNCH) against PIP on our voice path (its "
                             "CRUNCH now the track's Character), each algorithm on one phrase. Mark whether you hear a "
                             "difference and which you would keep.",
                     "rows": rows})


def lava_fit():
    out = R / "build/h1-lava-fit"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    factory = json.loads(subprocess.check_output([sys.executable, str(R / "tools/gen_presets.py"), "--json"]))
    shipped = {p["name"]: p for p in factory if p["engine"] == "h1" and p["x"][0] == 3}
    # Pure supplies the h1 engine and open track filter. Override the remaining sound bytes with LAVA's defaults
    # from tools/presets/h1.py, so the X2-only cases do not require a named LAVA preset.
    defaults = ("x1=3", "e1=44", "e2=64", "e3=0", "e4=38", "a=6", "d=110", "s=102", "r=88", "send1=0", "send2=13")
    rows = []
    for algo, name in enumerate(LAVA_ALGO):
        preset = f"lava {name}"
        if preset in shipped:
            octave = shipped[preset]["octave"]
            b = ours(preset, phrase=LAVA_PHRASE)
            label = f"ours, the preset {preset}"
        else:
            octave = 0
            sets = tuple(arg for value in (*defaults, f"x2={algo}") for arg in ("--set", value))
            b = ours("pure", sets, LAVA_PHRASE)
            label = f"ours, LAVA defaults on {name}"
        # h1's reference runner takes note numbers directly. Match the preset's sounding register.
        ref_phrase = " ".join(f"{t}:{int(note) + 12 * octave}:{vel}:{dur}"
                              for t, note, vel, dur in (event.split(":") for event in LAVA_PHRASE.split()))
        rows.append(row(f"h1's LAVA {name}", h1_side(exe, 3, algo, ref_phrase), label, b, "LAVA",
                        f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-lava-fit:v1", "rng": "h1-lava-fit-2026-11-26",
                     "eyebrow": "Reson-8 · h1", "title": "LAVA Listening Round",
                     "lede": "Hear h1 and RESON-8 play the same LAVA phrase at 120 BPM. The eight bass algorithms "
                             "use the lower register. HOOVER plays in its preset's lead register.",
                     "rows": rows})


def turbo_fit():
    out = R / "build/h1-turbo-fit"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    factory = json.loads(subprocess.check_output([sys.executable, str(R / "tools/gen_presets.py"), "--json"]))
    shipped = {p["name"]: p for p in factory if p["engine"] == "h1" and p["x"][0] == 4}
    # (pure supplies the h1 engine and the open track filter; the rest are the bytes tools/presets/h1.py turbo()
    # writes, for an algorithm on X2 only)
    defaults = ("x1=4", "e1=57", "e2=25", "e3=70", "e4=32", "a=10", "d=112", "s=89", "r=106", "send1=30", "send2=51")
    rows = []
    for algo, name in enumerate(TURBO_ALGO):
        preset = name if name in ("cruise", "arcade") else f"turbo {name}"
        phrase = LAVA_PHRASE if name == "slap" else PHRASE      # (SLAP is a bass: an octave down, on both sides)
        if preset in shipped:
            octave = shipped[preset]["octave"]
            b = ours(preset, phrase=phrase)
            label = f"ours, the preset {preset}"
        else:
            octave = 0
            sets = tuple(arg for value in (*defaults, f"x2={algo}") for arg in ("--set", value))
            b = ours("pure", sets, phrase)
            label = f"ours, TURBO defaults on {name}"
        ref_phrase = " ".join(f"{t}:{int(note) + 12 * octave}:{vel}:{dur}"
                              for t, note, vel, dur in (event.split(":") for event in phrase.split()))
        rows.append(row(f"h1's TURBO {name}", h1_side(exe, 4, algo, ref_phrase), label, b, "TURBO",
                        f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-turbo-fit:v1", "rng": "h1-turbo-fit-2026-11-26",
                     "eyebrow": "Reson-8 · h1", "title": "TURBO Listening Round",
                     "lede": "Hear h1 and RESON-8 play the same TURBO phrase at 120 BPM. SLAP plays an octave down; "
                             "each row is at its preset's register on both sides.",
                     "rows": rows})


def turbo_attack():
    out = R / "build/h1-turbo-attack"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    rows = []
    for algo, name, phrase in ((5, "lead", PHRASE), (2, "slap", LAVA_PHRASE)):
        preset = f"turbo {name}"
        a0 = ours(preset, ("--set", "a=0"), phrase)
        rows.append(row(f"h1's TURBO {name}", h1_side(exe, 4, algo, phrase), f"ours, {preset} attack 0", a0, "TURBO",
                        f"{name}: different? which to keep?"))
        rows.append(row(f"ours, {preset} attack 10", ours(preset, phrase=phrase), f"ours, {preset} attack 0", a0,
                        "TURBO", f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-turbo-attack:v1", "rng": "h1-turbo-attack-2026-11-26",
                     "eyebrow": "Reson-8 · h1", "title": "TURBO Attack Round",
                     "lede": "LEAD and SLAP at 120 BPM: h1's against ours with a faster attack, and ours at two attacks.",
                     "rows": rows})


def turbo_seed():
    out = R / "build/h1-turbo-seed"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    h1a, h1b = h1_side(exe, 4, 5, PHRASE), h1_side(exe, 4, 5, PHRASE, seed=0x13572468)
    a0 = ours("turbo lead", ("--set", "a=0"), PHRASE)
    rows = [row("h1's TURBO lead", h1a, "h1's TURBO lead, another seed", h1b, "TURBO", "lead: different? which to keep?"),
            row("h1's TURBO lead, another seed", h1b, "ours, turbo lead attack 0", a0, "TURBO",
                "lead: different? which to keep?")]
    round_page.page({"out": out, "store": "ppl-draft:h1-turbo-seed:v1", "rng": "h1-turbo-seed-2026-11-26",
                     "eyebrow": "Reson-8 · h1", "title": "TURBO Lead Seed Round",
                     "lede": "LEAD at 120 BPM: h1's against itself with other random draws per note, and against ours.",
                     "rows": rows})


def turbo_width():
    out = R / "build/h1-turbo-width"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    drawn, thin, square = h1_side(exe, 4, 5), h1_side(exe, 4, 5, r2=0.75), h1_side(exe, 4, 5, r2=0.0)
    q = "lead: different? which to keep?"
    rows = [row("h1's TURBO lead, as drawn", drawn, "h1's TURBO lead, every note thin", thin, "TURBO", q),
            row("h1's TURBO lead, every note thin", thin, "h1's TURBO lead, every note square", square, "TURBO", q),
            row("h1's TURBO lead, as drawn", drawn, "ours, the preset turbo lead", ours("turbo lead"), "TURBO", q)]
    round_page.page({"out": out, "store": "ppl-draft:h1-turbo-width:v1", "rng": "h1-turbo-width-2026-11-26",
                     "eyebrow": "Reson-8 · h1", "title": "TURBO Lead Width Round",
                     "lede": "LEAD at 120 BPM: the pulse width each note starts at, and h1's against ours once more.",
                     "rows": rows})


def koi_fit():
    out = R / "build/h1-koi-fit"
    exe = out / "bin/h1_phrase"
    build(exe, False)
    factory = json.loads(subprocess.check_output([sys.executable, str(R / "tools/gen_presets.py"), "--json"]))
    shipped = {p["name"]: p for p in factory if p["engine"] == "h1" and p["x"][0] == 5}
    # (pure supplies the h1 engine and the open track filter; the rest are the bytes tools/presets/h1.py koi()
    # writes, for an algorithm on X2 only)
    defaults = ("x1=5", "e1=64", "e2=38", "e3=64", "e4=10", "a=6", "d=114", "s=127", "r=120", "send1=28", "send2=58")
    rows = []
    for algo, (name, preset) in enumerate(zip(KOI_ALGO, KOI_PRESET)):
        if preset in shipped:
            octave = shipped[preset]["octave"]
            b = ours(preset)
            label = f"ours, the preset {preset}"
        else:
            octave = 0
            sets = tuple(arg for value in (*defaults, f"x2={algo}") for arg in ("--set", value))
            b = ours("pure", sets)
            label = f"ours, KOI defaults on {name}"
        ref_phrase = " ".join(f"{t}:{int(note) + 12 * octave}:{vel}:{dur}"
                              for t, note, vel, dur in (event.split(":") for event in PHRASE.split()))
        rows.append(row(f"h1's KOI {name}", h1_side(exe, 5, algo, ref_phrase), label, b, "KOI",
                        f"{name}: different? which to keep?"))
    round_page.page({"out": out, "store": "ppl-draft:h1-koi-fit:v1", "rng": "h1-koi-fit-2026-12-09",
                     "eyebrow": "Reson-8 · h1", "title": "KOI Listening Round",
                     "lede": "Hear h1 and RESON-8 play the same KOI phrase at 120 BPM: handpan, tongue drum, kalimba, "
                             "marimba, drops, gamelan, singing bowl and rain, each at its preset's register on both "
                             "sides.",
                     "rows": rows})


def ink():
    """INK as h1 plays it against the nearest sound we ship today, one row an algorithm (tools/preset_distance.py's
    measure picks the challenger: the same 24-band shape and loudness curve the twin rule uses)"""
    import preset_distance as pd
    out = R / "build/h1-ink"
    exe = build(out / "bin/h1_phrase", False)     # (INK is the gate's reference's now: no pin copy, no EXTRA)
    feat_dir = out / "features"
    feat_dir.mkdir(parents=True, exist_ok=True)

    def feats(x, tag):
        p = feat_dir / f"{tag}.wav"
        st = (np.clip(x, -1.0, 1.0) * 32767).astype("<i2")
        with wave.open(str(p), "wb") as w:
            w.setnchannels(1), w.setsampwidth(2), w.setframerate(round_page.SR)
            w.writeframes(st.tobytes())
        return pd.features(p)

    factory = json.loads(subprocess.check_output([sys.executable, str(R / "tools/gen_presets.py"), "--json"]))
    names = [p["name"] for p in factory if p["engine"] not in ("kit", "midi")]   # (a kit plays drums, not a lead)
    print(f"h1_round: {len(names)} presets to compare against INK", flush=True)
    cand, cf = {}, {}
    for n in names:
        x = ours(n)
        cand[n] = x
        cf[n] = feats(x, "ours-" + re.sub(r"[^a-z0-9]+", "-", n.lower()))
    rows, nearest = [], {}
    for algo, name in enumerate(INK_ALGO):
        a = h1_side(exe, 7, algo)
        fa = feats(a, f"h1-ink-{name}")
        d, near = min((pd.dist(fa, cf[n]), n) for n in names)
        nearest[name] = (near, d)
        print(f"  {name:9s} nearest {near} at {d:.2f} dB", flush=True)
        rows.append(row(f"h1's INK {name}", a, f"ours, {near}", cand[near], "INK",
                        f"{name}: different? which to keep?"))
    (out / "nearest.txt").write_text("".join(f"{a}\t{n}\t{d:.2f}\n" for a, (n, d) in nearest.items()))
    round_page.page({"out": out, "store": "ppl-draft:h1-ink:v1", "rng": "h1-ink-2026-12-12",
                     "eyebrow": "Reson-8 · h1 · the last open port", "title": "INK Listening Round",
                     "lede": "INK as h1 plays it (its own code, its own envelope, its own filter) against the sound "
                             "RESON-8 ships today that comes nearest to it, one phrase at 120 BPM and one loudness a "
                             "pair. The nearest is not an imitation: our engines have not been fitted to INK. Mark "
                             "whether you hear a difference; where you do, which you would keep. A row whose h1 side "
                             "is different and kept is one to fit before any port is planned.",
                     "rows": rows})


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "tide-fit" and a[1] == "--algos":
        tide_fit([n for n in a[2].split(",") if n])
    elif len(a) != 1 or a[0] not in ("sine", "tide-fit", "pip-fit", "lava-fit", "turbo-fit", "turbo-attack", "turbo-seed", "turbo-width", "koi-fit", "rotate", "ink"):
        sys.exit(__doc__)
    else:
        {"sine": sine, "ink": ink, "tide-fit": tide_fit, "pip-fit": pip_fit, "lava-fit": lava_fit, "turbo-fit": turbo_fit, "turbo-attack": turbo_attack, "turbo-seed": turbo_seed, "turbo-width": turbo_width, "koi-fit": koi_fit, "rotate": rotate}[a[0]]()
