# SPDX-License-Identifier: MPL-2.0
"""frames by ear: the new engine against our nearest, and one of the fork's own patches against the fork's own render.

The landing owes this round (docs/reson8/43-frames-engine-landing-2026-11-23.md §7, "No ear"): does `frames` earn a
place beside the nearest sound we already have, and is the engine that was ported the one the fork plays? Four pairs,
A/B in a random order (key.json — not to be opened before the marks are in), one A = B control a page:

  rows 1-3  our `frames` preset against our nearest in the same kind of sound, all on one phrase: a pulse pad (`wide
            pad`), PM (`digital`), lofi (`wave lead`);
  row 4     our `frames` engine playing a fork patch's bytes against the fork's own render of that patch. The patch
            is one of the fork's own from its 2026-10-29 round — `vowel pluck`, a scan envelope (X1 != 0), the part
            of the engine the fidelity question is about and the part no shipped frames preset moves (43 §9).

One phrase, because that is what "the same phrase" asks and because row 4's fork side cannot be given one: the fork's
own dry renderer (its tools/preset_scripts.c) plays a fixed phrase — three notes of 260 ms with a 40 ms gap, then a
four-note chord held 1300 ms — so every row plays that phrase. Both renderers wait in whole 256-sample blocks, which
is why our event times land on the fork's own samples (a wait of 260 ms renders 45 blocks, not 260 ms exactly); our
renderer's tail is its 1500 ms past the last event where the fork's is its own 1000 ms, so our side is 0.5 s longer
and the pair is padded to it (round_page.pair) rather than cut.

Our side is tools/render_par.sh: the real voice path, dry, the preset's own bytes, FX sends forced off. The fork's
side is the fork's own renderer, unmodified, compiled from <workspace>/fm1-loom at its pin 83f206e with the fork's own
generated tables: no file in the fork is written, and the fork is checked to be at that pin and clean. Nothing is
ported and nothing is installed: this builds a page and nothing else.

The pair, the WAVs, the key and the page are tools/round_page.py's, as every listening round's are.

Renders go to build/frames-round/{listen/NN-A.wav, listen/NN-B.wav, index.html, key.json}; the fork's build and its
own dry renders to build/frames-round/fork/.
    uv run --no-project --with numpy python tools/frames_ladder.py
    uv run --no-project --with numpy python tools/frames_ladder.py --check   (verifies the rows, writes no page)

`--check`'s gates are the ways this page could quietly say nothing. Each row's two sides must sound, be at one
loudness and peak at -1 dBFS (round_page.check_row); each side's audio must be the sound its label names (a
correlation against that side's own render, so a swapped pair cannot pass). The fork's and our headers must agree on
every parameter's index and on the four enum spaces, or a `--set` value would mean different bytes in the two trees;
the fork row's patch must be a scan envelope (X1 != 0); and our side of it must be the fork's own bytes everywhere
but the engine's number, which is the row's whole claim. The three nearest rows' presets must be ours, on the engine
the row names, and the four rows' `frames` sides (rows 1-3) one render.

Two limits, so nothing is over-read. The rows compare the sound, not the cost (that is measured separately, 43 §6),
and the fork row compares two implementations of one engine with no FX on either side: the fork's patches were tuned
on LOOM's tree, where the bus is not this one's.
"""
import json, os, re, subprocess, sys, tempfile, wave
from pathlib import Path
import numpy as np


sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402  (the pair, the WAVs, the key and the page every listening round shares)

R = Path(__file__).resolve().parents[1]
OUT = R / "build/frames-round"
RENDER = R / "tools/render_par.sh"           # this tree's voice path, dry (it rebuilds before every render)
FORK = R.parent / "fm1-loom"                 # the fork the engine was ported from (read only: nothing is written in it)
FORK_PIN = "83f206ed639e766ffad0ae62adde73b7f90f5017"
FCEN = OUT / "fork/gen"                      # the fork's own generated headers (its tables), built in our tree
FEXE = OUT / "fork/preset_scripts"           # the fork's own dry renderer, built from its sources
FDRY = OUT / "fork/dry"                      # its renders: one per jacquard preset
FRAME = "frames"                             # the sound under test: the engine's first preset
CC = os.environ.get("CC", "cc")
PY = os.environ.get("PYTHON", sys.executable)

# every row's phrase: three notes of 260 ms with a 40 ms gap, then C E G B held 1300 ms (the fork's own dry
# renderer's phrase — see the docstring for why the whole round plays it)
PHRASE = ("0:60:100:260 300:64:100:260 600:67:100:260 "
          "900:60:100:1300 900:64:100:1300 900:67:100:1300 900:71:100:1300")

# rows 1-3: our preset, the engine the row says it is, and the kind of sound it stands for
NEAREST = [("wide pad", "pulse", "a pad"), ("digital", "pm", "a pluck"), ("wave lead", "lofi", "a lead")]

# row 4: one of the fork's own recipes (its tools/presets/jacquard.py, the 2026-10-29 round), by the name its own
# generated table carries — a scan envelope, the part of the engine this port added
FORK_PATCH = "vowel pluck"

# render_par.c's --set names (synth.h's TP_*, lower case): what a side's bytes can be given by hand. A name the
# renderer does not hold exits 2, so this list cannot drift silently; the two names it cannot reach — engine and bend
# range — are the row-4 gate's business (the engine's number is the one byte that differs between the trees, and
# TP_BEND is a performance setting with no wheel in a render).
SETS = ["e1", "e2", "e3", "e4", "x1", "x2", "x3", "x4", "vmode", "porta", "volume", "a", "d", "s", "r",
        "fa", "fd", "fs", "fr", "cut", "res", "fenv", "ktrk", "ftype", "send1", "send2", "ltype", "lspeed", "lamt",
        "ldest", "lx", "lx2", "ctype", "camt", "ctone", "cmix", "oct"]

TITLE = ("frames by ear", "RESON-8 · frames against our nearest, and against the fork's own render")
LEDE = ("<b>Four pairs, one phrase</b> — the new <b>frames</b> engine against the nearest sound we already have, each "
        "playing the same notes, dry and centred; and one row against the fork's own render of a patch the port came "
        "from. A and B are in a random order (one row is a control you won't be told about). Switch between A and B "
        "while it plays; the position carries over. Mark every row, press <b>Show my marks</b> and paste the line "
        "into the chat. Reveal only after that."
        "<br><br>Rows 1–3 ask <b>does frames earn a place beside this?</b> — our <code>frames</code> preset against a "
        "pulse pad (<code>wide pad</code>), PM (<code>digital</code>) and lofi (<code>wave lead</code>). Row 4 asks "
        "<b>is it the fork's engine?</b> — our frames playing one of the fork's own patches, a <b>scan envelope</b> "
        "patch (the part of the engine the port's fidelity question is about, and the part no shipped frames preset "
        "moves), against the fork's own render of that same patch. Both sides are the patch's own bytes, dry, FX "
        "sends off, at one loudness. The phrase is three notes and a held chord: the fork's own renderer plays a "
        "fixed phrase, so that is the phrase every row plays. The rows say nothing about cost, which is measured "
        "separately.")

# the parameter map, the enums and the preset table as a tree's own headers say them: compiled against the tree's
# headers, so a `--set` value and the fork's own bytes are compared in one tree's numbers (and the two compared)
DUMP = r"""#include <stdio.h>
#include "synth.h"
#include "presets.h"
int main(void)
{
    static const struct { const char *n; int i; } T[] = {
        {"ENGINE", TP_ENGINE}, {"E1", TP_E1}, {"E2", TP_E2}, {"E3", TP_E3}, {"E4", TP_E4},
        {"VMODE", TP_VMODE}, {"PORTA", TP_PORTA}, {"BEND", TP_BEND}, {"VOLUME", TP_VOLUME},
        {"A", TP_A}, {"D", TP_D}, {"S", TP_S}, {"R", TP_R},
        {"FA", TP_FA}, {"FD", TP_FD}, {"FS", TP_FS}, {"FR", TP_FR},
        {"CUT", TP_CUT}, {"RES", TP_RES}, {"FENV", TP_FENV}, {"KTRK", TP_KTRK}, {"FTYPE", TP_FTYPE},
        {"SEND1", TP_SEND1}, {"SEND2", TP_SEND2},
        {"LTYPE", TP_LTYPE}, {"LSPEED", TP_LSPEED}, {"LAMT", TP_LAMT}, {"LDEST", TP_LDEST}, {"LX", TP_LX},
        {"LX2", TP_LX2},
        {"CTYPE", TP_CTYPE}, {"CAMT", TP_CAMT}, {"CTONE", TP_CTONE}, {"CMIX", TP_CMIX},
        {"X1", TP_X1}, {"X2", TP_X2}, {"X3", TP_X3}, {"X4", TP_X4}, {"OCT", TP_OCT}
    };
    unsigned i;
    int k;
    for (i = 0; i < sizeof T / sizeof T[0]; i++)
        printf("TP %s %d\n", T[i].n, T[i].i);
    printf("ENUM VM %d %d %d\n", VM_POLY, VM_MONO, VM_LEGATO);
    printf("ENUM FT %d %d %d %d %d %d\n", FT_LP24, FT_LADDER, FT_LP12, FT_HP12, FT_BP12, FT_DYNAMIC);
    printf("ENUM LT %d %d %d %d %d\n", LT_OFF, LT_WAVE, LT_WOBBLE, LT_DRIFT, LT_PUMP);
    printf("ENUM CT %d %d %d %d %d %d %d %d\n", CT_OFF, CT_DRIVE, CT_FOLD, CT_CRUSH, CT_RING, CT_TILT, CT_TAPE,
           CT_SAMPLER);
    printf("NTP_SOUND %d\n", NTP_SOUND);
    for (k = 0; k < (int)(sizeof PRESETS / sizeof PRESETS[0]); k++) {
        int p;
        printf("PRESET %s", PRESETS[k].name);
        for (p = 0; p < NTP_SOUND; p++)
            printf(" %d", PRESETS[k].par[p]);
        printf("\n");
    }
    return 0;
}
"""


def run(cmd, cwd, what):
    """one command, its failure named (a tool that says nothing useful dies quietly otherwise)"""
    r = subprocess.run([str(c) for c in cmd], cwd=str(cwd), capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"frames_ladder: {what}: {r.stderr.strip() or r.stdout.strip()}")
    return r.stdout


def dump(tree, inc, exe, what):
    """a tree's own headers as data: its parameter indices, its four enum spaces and its preset table, printed by a
    program compiled against its headers"""
    src = OUT / "tp_dump.c"
    src.write_text(DUMP)
    run([CC, "-O2", "-std=c99", *inc, "-o", exe, src, "-lm"], tree, f"{what}: tp_dump")
    out = run([exe], tree, f"{what}: tp_dump")
    d = {"tp": {}, "enum": {}, "presets": {}, "ntp_sound": None}
    for line in out.splitlines():
        w = line.split()
        if w[0] == "TP":
            d["tp"][w[1]] = int(w[2])
        elif w[0] == "ENUM":
            d["enum"][w[1]] = [int(v) for v in w[2:]]
        elif w[0] == "NTP_SOUND":
            d["ntp_sound"] = int(w[1])                       # (printed before the presets: the name's ends)
        elif w[0] == "PRESET":
            d["presets"][" ".join(w[1:-d["ntp_sound"]])] = [int(v) for v in w[-d["ntp_sound"]:]]
    return d


def fork():
    """the fork at its pin, its own renderer built from its sources and its tables, and its own dry renders.

    The fork is read, never written: its generated headers are made by its own tools into our build dir and put first
    on the include path, so what its renderer plays is its own table; its working tree is only read."""
    head = run(["git", "-C", FORK, "rev-parse", "HEAD"], R, "the fork's head").strip()
    if head != FORK_PIN:
        sys.exit(f"frames_ladder: the fork is at {head}, not the pin {FORK_PIN} the landing ported: the pair would be "
                 "against another tree")
    if run(["git", "-C", FORK, "status", "--porcelain"], R, "the fork's status").strip():
        sys.exit(f"frames_ladder: the fork has uncommitted changes, so its pin does not name the code the row's side "
                 "would play")
    FCEN.mkdir(parents=True, exist_ok=True)
    for tool, out in (("gen_presets.py", "presets.h"), ("gen_meng.py", "meng_tab.h"),
                      ("gen_hybrid.py", "hybrid_set.h"), ("gen_wavetables.py", "wavetables.h")):
        run([PY, FORK / "tools" / tool, FCEN / out], FORK, f"the fork's {tool}")
    mods = re.search(r'^DSP_MODS="([^"]+)"', (FORK / "tests/host/dsp_srcs.sh").read_text(), re.M)
    if not mods:
        sys.exit("frames_ladder: the fork's tests/host/dsp_srcs.sh names no DSP_MODS")
    FEXE.parent.mkdir(parents=True, exist_ok=True)
    run([CC, "-O2", "-std=c99", "-DPLAT_HOST", f"-I{FCEN}", "-Iapp/build/gen", "-Iapp/dsp", "-Iapp",   # lint_build_out: the fork builds into its app/build
         "-Ibase/include", "-o", FEXE, "tools/preset_scripts.c", "app/dsp/synth.c", "app/dsp/drumline.c",
         *mods.group(1).split(), "-lm"], FORK, "the fork's preset_scripts")
    FDRY.mkdir(parents=True, exist_ok=True)
    run([FEXE, FDRY, "--engine", "jacquard"], FORK, "the fork's dry renders")
    tables()
    return dump(FORK, [f"-I{FCEN}", "-Iapp/build/gen", "-Iapp/dsp", "-Iapp", "-Ibase/include"],   # lint_build_out: the fork's tree
                FCEN / "tp_dump", "the fork")


def our_gen():
    """this tree's generated headers, from their own generators. The firmware writes build/app/gen and the host suite
    fills build/gen, so a clean firmware build would leave `dump`'s `#include "presets.h"` with nothing to read:
    `--check` is the documented command and must not depend on a suite having run first."""
    gen = R / "build/gen"
    gen.mkdir(parents=True, exist_ok=True)
    run([PY, R / "tools/gen_presets.py", gen / "presets.h"], R, "this tree's gen_presets.py")


def wt_table(path):
    """WT's initialiser in a generated header, as the bytes of its int8 samples (the fork's single header holds sizes
    and WT together; this tree's wavetables_data.h holds WT alone, so the two are compared by the table)"""
    body = re.sub(r"/\*.*?\*/", "", path.read_text(), flags=re.S).split("WT[", 1)[1].split("=", 1)[1]
    return bytes(int(v) & 0xFF for v in re.findall(r"-?\d+", body))


def tables():
    """the fork's tables are the ones this tree ships: the two generators' table bytes, equal (a frames voice reads a
    table, so two sets of frames would make a comparison of tables, not of engines)"""
    mine = R / "build/gen/wavetables.h"
    run([PY, R / "tools/gen_wavetables.py", mine], R, "this tree's gen_wavetables.py")
    ours, theirs = wt_table(R / "build/gen/wavetables_data.h"), wt_table(FCEN / "wavetables.h")
    if not ours or ours != theirs:
        sys.exit("frames_ladder: the fork's WT is not this tree's (build/gen/wavetables_data.h): the two sides "
                 "would read different tables")


def engines(tree):
    """a tree's presets and their engines by the tree's own recipes (tools/gen_presets.py --json): the engine a row
    says a preset is, without a number that means one thing here and another there"""
    out = run([PY, tree / "tools/gen_presets.py", "--json"], tree, f"{tree.name}: gen_presets --json")
    return {p["name"]: p["engine"] for p in json.loads(out)}


def fork_wav(name):
    """the fork's own dry render of its preset `name` (its own file naming: NN-jacquard-name.wav, spaces to _)"""
    hits = sorted((FDRY / "dry").glob(f"*-jacquard-{name.replace(' ', '_')}.wav"))
    if len(hits) != 1:
        sys.exit(f"frames_ladder: the fork rendered {len(hits)} files for {name!r}: is it one of its presets?")
    with wave.open(str(hits[0])) as w:                       # the fork writes mono 16 bit at the render rate
        if (w.getnchannels(), w.getsampwidth(), w.getframerate()) != (1, 2, rp.SR):
            sys.exit(f"frames_ladder: {hits[0].name}: not mono 16 bit at {rp.SR} Hz")
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float) / 32768.0


def ours(preset, events, sets=()):
    """our side of a pair: the real voice path, dry, the preset's own bytes (sets: --set overrides, for the patch the
    factory does not ship)"""
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(RENDER), f.name, "--preset", preset, *sets, events],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"frames_ladder: render_par {preset}: {r.stderr.strip()}")
        return np.fromfile(f.name, dtype="<f4").astype(float)


def pair_row(a_label, a, b_label, b, section, question):
    """one row as the listener hears it (round_page.pair) and the two sides it was built from (check() holds the
    labels to them)"""
    x, y, gain = rp.pair(a, b)
    return {"row": {"code": None, "section": section, "question": question, "A": a_label, "B": b_label,
                    "a": x, "b": y, "gain": gain},
            "sides": {a_label: a, b_label: b}}


def same_patch(our_d, fork_d, name):
    """row 4's two sides are one patch: the fork's own bytes, and the `--set` list that puts them on our engine.

    Every byte we can set comes from the fork's own table; the ones we cannot — the engine's number (the fork's
    jacquard, our frames) and the bend range, a performance setting no render sends — must already agree, which the
    comparison below asserts rather than assumes."""
    tp = fork_d["tp"]
    if name not in fork_d["presets"]:
        sys.exit(f"frames_ladder: the fork's table has no preset {name!r}")
    patch = fork_d["presets"][name]
    if patch[tp["X1"]] == 0:
        sys.exit(f"frames_ladder: {name!r} has X1 {patch[tp['X1']]}: the row's claim is a scan envelope (X1 != 0)")
    if FRAME not in our_d["presets"]:
        sys.exit(f"frames_ladder: this tree has no factory preset {FRAME!r}")
    sets = [w for k in SETS for w in ("--set", f"{k}={patch[tp[k.upper()]]}")]
    eff = list(our_d["presets"][FRAME])
    for k in SETS:
        eff[tp[k.upper()]] = patch[tp[k.upper()]]
    differ = [n for n, i in tp.items() if n != "ENGINE" and 0 <= i < our_d["ntp_sound"] and eff[i] != patch[i]]
    if differ:
        sys.exit(f"frames_ladder: {name!r}: our side would not be the fork's patch: {', '.join(differ)} differ")
    return patch, sets


def build():
    fork_d = fork()
    our_gen()
    our_d = dump(R, ["-Ibuild/gen", "-Iapp/dsp", "-Iapp", "-Ibase/include"], OUT / "tp_dump_ours", "this tree")
    maps_agree(our_d, fork_d)
    ours_eg, fork_eg = engines(R), engines(FORK)
    for name, eg in [(FRAME, "frames")] + [(p, e) for p, e, _ in NEAREST]:
        if ours_eg.get(name) != eg:
            sys.exit(f"frames_ladder: our preset {name!r} is {ours_eg.get(name)!r}, not {eg!r}: the row says it is")
    if fork_eg.get(FORK_PATCH) != "jacquard":
        sys.exit(f"frames_ladder: the fork's {FORK_PATCH!r} is {fork_eg.get(FORK_PATCH)!r}, not jacquard's")
    patch, sets = same_patch(our_d, fork_d, FORK_PATCH)

    built = []
    f = ours(FRAME, PHRASE)                                  # the sound under test: one render, three rows
    for preset, engine, kind in NEAREST:
        built.append(pair_row(f"our {FRAME}", f, f"our {engine} {preset}", ours(preset, PHRASE),
                              section=f"frames against {engine}",
                              question=f"{kind} on one phrase — our {FRAME} against our {engine} {preset}"))
    built.append(pair_row(f"our {FRAME} playing the fork's {FORK_PATCH}", ours(FRAME, PHRASE, sets),
                          f"the fork's own {FORK_PATCH}", fork_wav(FORK_PATCH),
                          section=f"frames against the fork ({FORK_PATCH})",
                          question=f"a scan-envelope pluck — our {FRAME} playing the fork's patch against the "
                                   f"fork's own render of it"))
    return built, (our_d, fork_d, patch, f)


def maps_agree(our_d, fork_d):
    """the two trees in one set of numbers: a parameter's index and the four enum spaces the bytes are named in. A
    `--set` value means a byte, so a map that moved would make row 4 compare two different patches."""
    if our_d["ntp_sound"] != fork_d["ntp_sound"]:
        sys.exit(f"frames_ladder: the trees keep {our_d['ntp_sound']} and {fork_d['ntp_sound']} sound parameters")
    for name, i in fork_d["tp"].items():
        if our_d["tp"].get(name) != i:
            sys.exit(f"frames_ladder: {name} is {i} in the fork and {our_d['tp'].get(name)} here")
    for k, v in fork_d["enum"].items():
        if our_d["enum"].get(k) != v:
            sys.exit(f"frames_ladder: the {k} enums differ: the fork's {v}, ours {our_d['enum'].get(k)}")


def check(built, dumps):
    """every row as the listener hears it, the labels held to their audio, and the gates that say the page is about
    what it claims"""
    our_d, fork_d, patch, frames_side = dumps
    for r in built:
        row = r["row"]
        tags = f"frames: {row['question']}"
        rp.check_row(row, r["sides"][row["A"]], r["sides"][row["B"]], tags)
        for side in ("A", "B"):                              # (either side may be A: that is the round)
            was = r["sides"][row[side]]
            if np.corrcoef(row[side.lower()][:len(was)], was)[0, 1] < 0.999:
                sys.exit(f"frames_ladder: {tags}: {side} is labelled {row[side]!r} but is not that render")
        print(f"  {row['section']}: {row['question']}\n"
              f"    {len(r['sides'][row['A']]) / rp.SR:.2f} s vs {len(r['sides'][row['B']]) / rp.SR:.2f} s, matched at "
              f"{row['gain']:.3f}x, peaks "
              f"{20 * np.log10(max(np.abs(row['a']).max(), np.abs(row['b']).max())):.1f} dBFS")
    for r in built[:3]:
        if not np.array_equal(frames_side, r["sides"][f"our {FRAME}"]):
            sys.exit(f"frames_ladder: rows 1-3 do not play one {FRAME}: the sound under test is one render")
    print(f"  the fork's {FORK_PATCH} (X1 {patch[fork_d['tp']['X1']]}): our side is the fork's {our_d['ntp_sound']} "
          f"bytes, the engine's number the only one that differs (the fork's jacquard, our frames)")
    rp.control_row(built[0]["row"])                          # (page() builds the same row: the gate runs what prints)
    print(f"frames: {len(built) + 1} rows check out (the last a control)")


def page(built):
    rp.page({"out": OUT, "store": "ppl-draft:frames-round:v2", "title": TITLE[0], "eyebrow": TITLE[1],
             "lede": LEDE, "rows": [r["row"] for r in built], "rng": "frames-round"})


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="frames against our nearest and against the fork's own render, blind "
                                             "pairs")
    ap.add_argument("--check", action="store_true", help="verify the rows, write no page")
    args = ap.parse_args(argv)
    if not RENDER.exists():
        sys.exit(f"frames_ladder: {RENDER} is missing")
    if not FORK.exists():
        sys.exit(f"frames_ladder: the fork is not at {FORK}")
    OUT.mkdir(parents=True, exist_ok=True)
    built, dumps = build()
    if args.check:
        check(built, dumps)
        return
    page(built)


if __name__ == "__main__":
    main(sys.argv[1:])
