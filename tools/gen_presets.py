#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""LOOM-8's factory presets: the recipes in tools/presets/*.py (tools/presets/lib.py says how one is written) into
the PRESETS table app/dsp/synth.c includes, each value by its parameter's name (synth.h TP_*), so a change of the
layout cannot shift them. The presets go in the engines' order (synth.h EG_*: an engine's first is its sound in a
new project), each engine's in groups (ordered below): by role, h1's by instrument, the hybrid's by family; within a
group in the order the files list them (FILES, then any other file, by name).
  tools/gen_presets.py OUT.h        (run by the build: app/fm1.toml gen; the host tests run it too)
  tools/gen_presets.py --json       the presets as JSON (the checks, the docs)
  tools/gen_presets.py OUT.h --region   also the region's part (the app's build, app/fm1.toml gen): beside OUT.h
                                    presets.bin (every preset's bytes, tools/presets_dump.c: gen_instruments.py --presets
                                    puts them in run B), presets_meta.h (their count, length and CRC-32: the app takes the
                                    region's only when both agree) and presets_fallback.h (the built-in set the app uses
                                    without them: each engine's first preset, its sound in a new project and on ENGINE)"""
import json
import os
import subprocess
import tempfile
import zlib
import runpy
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "presets"))
sys.path.insert(0, str(HERE))
import lib  # noqa: E402
import gen_out  # noqa: E402

FILES = ["felt", "ep200", "guitar", "steel", "bass", "harp", "violin", "cello", "flute", "trumpet",   # (the hybrid's, in the
         "pm", "pulse", "lofi", "frames", "h1", "vox", "strings", "chord"]        # order they are listed: by family)
# a preset's engine as its enum: "felt" is synth.h's EG_HYBRID (EG_FELT does not exist)
ENUM = {"felt": "hybrid"}
# the roles' order in an engine's list (ordered); every one of lib.ROLES
ROLE_ORDER = ["keys", "pluck", "bell", "pad", "strings", "chord", "voice", "brass", "stab", "lead", "bass", "drum", "fx",
              "loop"]


def ordered(ps):
    """the presets in the engines' order and, within one, in groups, so a preset added later lands with its like: the
    hybrid's as the files list them, by instrument family; h1's by instrument (X1); any other engine's by main role, its
    first preset's role first (so that one stays the engine's first), then ROLE_ORDER. Within a group, the files' order"""
    first = {}
    for p in ps:
        first.setdefault(p["engine"], p["role"])

    def key(p):
        e = p["engine"]
        group = (0 if e == "felt" else p["x"][0] if e == "h1" else
                 -1 if p["role"] == first[e] else ROLE_ORDER.index(p["role"]))
        return lib.ENGINES.index(e), group
    return sorted(ps, key=key)


def load():
    names = [f for f in FILES if (HERE / "presets" / f"{f}.py").exists()]
    names += sorted(p.stem for p in (HERE / "presets").glob("*.py")
                    if p.stem not in FILES and p.stem != "lib" and not p.stem.startswith("_"))
    for n in names:
        runpy.run_path(str(HERE / "presets" / f"{n}.py"), run_name="presets." + n)
    nf = len(lib.PRESETS)                            # (the factory's: a measurement patch is never one)
    if os.environ.get("XY_PADMAX", "0") == "1":    # (the measurement build's patches, _*.py: after the factory's)
        for n in sorted(p.stem for p in (HERE / "presets").glob("_*.py")):
            runpy.run_path(str(HERE / "presets" / f"{n}.py"), run_name="presets." + n)
    # by engine, in groups within one (ordered): the factory presets keep their indices with or without the
    # measurement patches, and those stay after them
    ps = ordered(lib.PRESETS[:nf]) + lib.PRESETS[nf:]
    seen = set()
    for p in ps:
        assert p["name"] not in seen, f"two presets named {p['name']}"
        seen.add(p["name"])
        # (RANDOMIZE T2 TO T8 draws from them by role alone, for a synth track: app/project.c project_random_sound)
        assert p["engine"] not in ("midi", "kit"), f"{p['name']}: a factory preset is a synth's sound, not {p['engine']}'s"
    return ps


def c_of(p):
    lf, ch, fl = p["lfo"], p["char"], p["filter"]
    dest = lib.DESTS.index(lf[3]) if lf[0] in ("off", "wave", "drift") else lf[3]
    f = [("ENGINE", "EG_" + ENUM.get(p["engine"], p["engine"]).upper())]
    f += [(f"E{i + 1}", v) for i, v in enumerate(p["knobs"])]
    f += [("VMODE", "VM_" + p["mode"].upper()), ("PORTA", p["glide"]), ("BEND", p["bend"]), ("VOLUME", p["volume"])]
    f += list(zip(("A", "D", "S", "R"), p["amp"])) + list(zip(("FA", "FD", "FS", "FR"), p["fenv"]))
    f += [("CUT", fl[1]), ("RES", fl[2]), ("FENV", fl[3]), ("KTRK", fl[4]), ("FTYPE", "FT_" + fl[0].upper())]
    f += [("SEND1", p["sends"][0]), ("SEND2", p["sends"][1])]
    f += [("LTYPE", "LT_" + lf[0].upper()), ("LSPEED", lf[1]), ("LAMT", lf[2]), ("LDEST", dest), ("LX", lf[4]),
          ("LX2", lf[5])]
    f += [("CTYPE", "CT_" + ch[0].upper()), ("CAMT", ch[1]), ("CTONE", ch[2]), ("CMIX", ch[3])]
    f += [(f"X{i + 1}", v) for i, v in enumerate(p["x"])] + [("OCT", p["octave"] + 2)]
    body = ", ".join(f"[TP_{k}] = {v}" for k, v in f)
    roles = f"RL_{p['role'].upper()}" + (f" | RL_2ND(RL_{p['second'].upper()})" if p["second"] else "")
    return f'    {{"{p["name"]}", {{{body}}}, {roles}}},'


NAME_MAX = 11                                      # synth.h PRESET_NAME (12) less its 0


def region(out, ps, text):
    """presets.bin, presets_meta.h and presets_fallback.h beside out (see the top)"""
    gen = Path(out).resolve().parent
    root = HERE.parent
    with tempfile.TemporaryDirectory() as td:
        exe, binf = Path(td) / "presets_dump", Path(td) / "presets.bin"
        cc = os.environ.get("CC", "cc")
        r = subprocess.run([cc, "-std=c99", "-DPLAT_HOST", "-I" + str(root / "app" / "dsp"), "-I" + str(root / "app"),
                            "-I" + str(root / "base" / "include"), "-I" + str(gen), str(HERE / "presets_dump.c"),
                            "-o", str(exe)], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"gen_presets: tools/presets_dump.c did not build:\n{r.stderr}")
        if subprocess.run([str(exe), str(binf)]).returncode:
            sys.exit("gen_presets: tools/presets_dump failed")
        data = binf.read_bytes()
    if len(data) % len(ps):
        sys.exit(f"gen_presets: {len(data)} B is not {len(ps)} presets")
    size = len(data) // len(ps)
    for i, p in enumerate(ps):                      # (the bytes are the table's: each name where it should be)
        if data[i * size:i * size + len(p["name"])] != p["name"].encode() or data[i * size + len(p["name"])] != 0:
            sys.exit(f"gen_presets: preset {i}'s bytes do not start with its name {p['name']!r}")
    first = {}
    for i, p in enumerate(ps):
        first.setdefault(p["engine"], i)
    core = sorted(first.values())
    gen_out.write(gen / "presets.bin", data)
    gen_out.write(gen / "presets_meta.h",
        "/* generated by tools/gen_presets.py --region: the factory presets the region's run B carries */\n"
        "#pragma once\n"
        f"#define NPRESETS_ALL {len(ps)}u\n"
        f"#define PRESETS_LEN {len(data)}u          /* NPRESETS_ALL x sizeof(preset_t) */\n"
        f"#define PRESETS_CRC {zlib.crc32(data):#010x}u   /* CRC-32 (zlib's) of those bytes */\n")
    rows = [line for line in text.split("\n") if line.startswith("    {\"")]
    gen_out.write(gen / "presets_fallback.h",
        "/* generated by tools/gen_presets.py --region: without the region's presets, each engine's first (its sound in a\n"
        " * new project and on ENGINE), at its own index in the whole set */\n"
        "#pragma once\n"
        f"#define NPRESETS_CORE {len(core)}u\n"
        "static const uint8_t PRESETS_CORE_AT[NPRESETS_CORE] = {" + ", ".join(map(str, core)) + "};\n"
        "static const preset_t PRESETS_CORE[NPRESETS_CORE] = {\n" + "\n".join(rows[i] for i in core) + "\n};\n")
    print(f"presets: {len(ps)} x {size} B = {len(data)} B for the region (CRC {zlib.crc32(data):#010x}); built in "
          f"without it: {', '.join(ps[i]['name'] for i in core)} ({len(core) * size} B)")


def main(argv):
    ps = load()
    if argv and argv[0] == "--json":
        print(json.dumps(ps, indent=1))
        return
    for p in ps:
        assert len(p["name"]) <= NAME_MAX, f"preset name {p['name']!r} longer than {NAME_MAX}"
    text = ("/* generated by tools/gen_presets.py from the recipes in tools/presets/: edit those, not this */\n"
            "_Static_assert(TP_OCT + 1 == NTP_SOUND, \"gen_presets.py: a preset names every sound parameter\");\n"
            "const preset_t PRESETS[] = {\n" + "\n".join(c_of(p) for p in ps) + "\n};\n")
    gen_out.write(argv[0], text)   # (unchanged: left alone, so nothing rebuilds for it)
    if argv[1:2] == ["--region"]:
        region(argv[0], ps, text)


if __name__ == "__main__":
    main(sys.argv[1:])
