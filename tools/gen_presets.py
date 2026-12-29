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
                                    presets.bin (every preset, packed: pack() below; gen_instruments.py --presets puts it
                                    in run B), presets_meta.h (their count, the pack's length and CRC-32: the app takes
                                    the region's only when both agree) and presets_fallback.h (the built-in pack the app
                                    uses without it: each engine's first preset, its sound in a new project and on
                                    ENGINE). app/presets.c reads both packs"""
import collections
import heapq
import json
import os
import struct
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
PAR_LEN = 39                                       # synth.h NTP_SOUND (region() checks the table's bytes against it)
PRESET_LEN = NAME_MAX + 1 + PAR_LEN + 1            # synth.h preset_t: the name, the sound, the roles
PACK_HEAD, PACK_GROUP = 12, 10                     # app/presets.c PS_HEAD, PS_GROUP


def huffman(seq):
    """a canonical Huffman code for seq: symbol -> (code, bits), and its table (the longest code's bits, how many codes of
    each length from 1, the symbols in the codes' order)"""
    counts = collections.Counter(seq)
    assert len(counts) > 1, "a Huffman code of one symbol has no bits"
    heap = [(w, i, (s,)) for i, (s, w) in enumerate(sorted(counts.items()))]
    heapq.heapify(heap)
    lens, i = dict.fromkeys(counts, 0), len(heap)
    while len(heap) > 1:
        (w1, _, s1), (w2, _, s2) = heapq.heappop(heap), heapq.heappop(heap)
        for s in s1 + s2:
            lens[s] += 1
        heapq.heappush(heap, (w1 + w2, i, s1 + s2))
        i += 1
    order = sorted(lens, key=lambda s: (lens[s], s))
    codes, code, bits = {}, 0, 0
    for s in order:
        code <<= lens[s] - bits
        bits = lens[s]
        codes[s] = code, bits
        code += 1
    n = collections.Counter(lens.values())
    return codes, bytes([bits] + [n[k + 1] for k in range(bits)] + order)


def pack(rows):
    """rows: (index, instrument, the preset's PRESET_LEN bytes), in the table's order, as app/presets.c reads them (the
    scheme of upstream LOOM's gen_presets.py pack, a7b5f554, with groups finer than an engine, the names in a stream of
    their own and the roles as they are):

      head        u16 the groups, then the bytes where the roles, the gaps', the values' and the names' tables start, and
                  the bit where the common sound does
      groups      one a run of presets of one engine, on h1 of one instrument, whose indices follow on: u16 its first
                  preset, u16 how many, u16 the bit where its sounds start, u16 the bit where its names do, u8 the
                  engine, u8 the instrument
      roles       a byte a preset
      the tables  huffman()'s
      sounds      (gap, value) pairs, each the bytes passed over and the new one's value, then a gap of PAR_LEN: the
                  common sound from zeros; then a group at a time its template from the common one, and each of its
                  presets from the template. A template's byte is its group's commonest, the common sound's the
                  templates'
      names       a group at a time, each a name's characters and a 0"""
    groups = []
    for k, inst, raw in rows:
        key = raw[NAME_MAX + 1], inst
        if not groups or groups[-1][0] != key or groups[-1][1] + len(groups[-1][2]) != k:
            groups.append((key, k, []))
        groups[-1][2].append(raw)

    def commonest(sounds):
        return bytes(collections.Counter(c).most_common(1)[0][0] for c in zip(*sounds))

    def pairs(sound, ref):
        out, last = [], -1
        for i, v in enumerate(sound):
            if v != ref[i]:
                out += [("gap", i - last - 1), ("val", v)]
                last = i
        return out + [("gap", PAR_LEN)]

    sounds = [[raw[NAME_MAX + 1:-1] for raw in g[2]] for g in groups]
    templates = [commonest(s) for s in sounds]
    base = commonest(templates)
    base_syms = pairs(base, bytes(PAR_LEN))
    sound_syms = [pairs(t, base) + [x for s in ss for x in pairs(s, t)] for t, ss in zip(templates, sounds)]
    name_syms = [[("name", c) for raw in g[2] for c in raw[:raw.index(0) + 1]] for g in groups]
    every = base_syms + [x for g in sound_syms + name_syms for x in g]
    code = {w: huffman([v for kind, v in every if kind == w]) for w in ("gap", "val", "name")}

    roles = bytes(raw[-1] for g in groups for raw in g[2])
    at = [PACK_HEAD + PACK_GROUP * len(groups)]
    for part in (roles, code["gap"][1], code["val"][1], code["name"][1]):
        at.append(at[-1] + len(part))
    bits = []

    def put(syms):
        start = at[-1] * 8 + len(bits)
        for kind, v in syms:
            c, n = code[kind][0][v]
            bits.extend(c >> i & 1 for i in range(n - 1, -1, -1))
        return start

    base_at = put(base_syms)
    sound_at = [put(g) for g in sound_syms]
    name_at = [put(g) for g in name_syms]
    assert at[-1] * 8 + len(bits) < 65536, "a pack's bit offsets are u16: 8 KB at most"
    data = struct.pack("<6H", len(groups), *at[:4], base_at)
    for (key, first, g), sa, na in zip(groups, sound_at, name_at):
        data += struct.pack("<4H2B", first, len(g), sa, na, *key)
    data += roles + code["gap"][1] + code["val"][1] + code["name"][1]
    bits += [0] * (-len(bits) % 8)
    data += bytes(sum(b << i for i, b in enumerate(bits[k:k + 8])) for k in range(0, len(bits), 8))
    for k, inst, raw in rows:                       # (each read back, as the app reads it)
        if unpack(data, k) != (inst, raw):
            sys.exit(f"gen_presets: packed preset {k} ({raw[:raw.index(0)].decode()}) does not read back")
    return data


def unpack(data, k):
    """preset k of a pack as app/presets.c reads it: (its instrument, its bytes), or None"""
    ngroups, roles, gaps, vals, names, base_at = struct.unpack_from("<6H", data)

    def sym(tab, bit):
        code = first = 0
        at = tab + 1 + data[tab]
        for n in data[tab + 1:at]:
            code = code << 1 | data[bit >> 3] >> (bit & 7) & 1
            bit += 1
            if code - first < n:
                return data[at + code - first], bit
            at += n
            first = first + n << 1
        sys.exit("gen_presets: a code the pack's table does not have")

    def apply(bit, par):
        i, bit = sym(gaps, bit)
        while i < PAR_LEN:
            par[i], bit = sym(vals, bit)
            g, bit = sym(gaps, bit)
            i += 1 + g
        return bit

    for g in range(ngroups):
        first, n, bit, name_bit, _engine, inst = struct.unpack_from("<4H2B", data, PACK_HEAD + PACK_GROUP * g)
        if first <= k < first + n:
            break
        roles += n
    else:
        return None
    par = bytearray(PAR_LEN)
    apply(base_at, par)
    bit = apply(bit, par)
    for _ in range(k - first):
        bit = apply(bit, bytearray(PAR_LEN))
    apply(bit, par)
    for _ in range(k - first + 1):
        name, c = b"", 1
        while c:
            c, name_bit = sym(names, name_bit)
            name += bytes([c])
    return inst, name.ljust(NAME_MAX + 1, b"\0") + bytes(par) + data[roles + k - first:roles + k - first + 1]


def region(out, ps):
    """presets.bin, presets_meta.h and presets_fallback.h beside out (see the top)"""
    gen = Path(out).resolve().parent
    root = HERE.parent
    with tempfile.TemporaryDirectory() as td:
        exe, binf = Path(td) / "presets_dump", Path(td) / "presets.raw"
        cc = os.environ.get("CC", "cc")
        r = subprocess.run([cc, "-std=c99", "-DPLAT_HOST", "-I" + str(root / "app" / "dsp"), "-I" + str(root / "app"),
                            "-I" + str(root / "base" / "include"), "-I" + str(gen), str(HERE / "presets_dump.c"),
                            "-o", str(exe)], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"gen_presets: tools/presets_dump.c did not build:\n{r.stderr}")
        if subprocess.run([str(exe), str(binf)]).returncode:
            sys.exit("gen_presets: tools/presets_dump failed")
        raw = binf.read_bytes()
    if len(raw) != PRESET_LEN * len(ps):
        sys.exit(f"gen_presets: {len(raw)} B is not {len(ps)} presets of {PRESET_LEN}")
    rows = [(i, p["x"][0] if p["engine"] == "h1" else 0, raw[i * PRESET_LEN:(i + 1) * PRESET_LEN])
            for i, p in enumerate(ps)]
    first = {}
    for (i, _inst, b), p in zip(rows, ps):          # (the bytes are the table's: each name where it should be)
        if b[:NAME_MAX + 1] != p["name"].encode().ljust(NAME_MAX + 1, b"\0"):
            sys.exit(f"gen_presets: preset {i}'s bytes do not start with its name {p['name']!r}")
        first.setdefault(p["engine"], i)
    core = sorted(first.values())
    data, few = pack(rows), pack([rows[i] for i in core])
    gen_out.write(gen / "presets.bin", data)
    gen_out.write(gen / "presets_meta.h",
        "/* generated by tools/gen_presets.py --region: the factory presets the region's run B carries */\n"
        "#pragma once\n"
        f"#define NPRESETS_ALL {len(ps)}u\n"
        f"#define PRESETS_LEN {len(data)}u          /* their pack's bytes (app/presets.c) */\n"
        f"#define PRESETS_CRC {zlib.crc32(data):#010x}u   /* CRC-32 (zlib's) of those bytes */\n")
    gen_out.write(gen / "presets_fallback.h",
        "/* generated by tools/gen_presets.py --region: without the region's presets, each engine's first (its sound in a\n"
        " * new project and on ENGINE), at its own index in the whole set: a pack as the region's (app/presets.c) */\n"
        "#pragma once\n"
        f"static const uint8_t PRESETS_CORE[{len(few)}] = {{\n" +
        "\n".join("    " + ", ".join(map(str, few[i:i + 24])) + "," for i in range(0, len(few), 24)) + "\n};\n")
    print(f"presets: {len(ps)} x {PRESET_LEN} B = {len(raw)} B packed in {len(data)} B for the region (CRC "
          f"{zlib.crc32(data):#010x}); built in without it: {', '.join(ps[i]['name'] for i in core)} ({len(few)} B)")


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
        region(argv[0], ps)


if __name__ == "__main__":
    main(sys.argv[1:])
