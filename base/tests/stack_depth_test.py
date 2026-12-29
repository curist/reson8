#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Henri David
"""tools/stack_depth.py and stack_ir.py, the static stack check (fm1.toml stack_check), on a made-up disassembly and IR:
the frames, the calls by address, a tail call, a switch's table as data, the interrupts nested a level each with the
fault path on top, a bounded and an unbounded recursion, and the indirect calls resolved through a struct's field, a
global, a local (the far call), a parameter, an indirect call's argument, with the fallbacks that keep it sound; and
tools/build.py's linker rewrite for fm1.toml main_stack / irq_stack. Run from the repo root:
  python3 tests/stack_depth_test.py"""
import importlib
import re
import struct
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sd = importlib.import_module("stack_depth")
build = importlib.import_module("build")

failed = 0


def check(what, ok):
    global failed
    print(("ok    " if ok else "FAIL  ") + what)
    failed += not ok


def dis(funcs):
    """{name: [instruction or (bytes, instruction), ...]} -> objdump -d's text, 4 bytes an instruction"""
    out, pc, at = [], 0x2000000, {}
    for f, lines in funcs.items():
        at[f] = pc
        pc += 4 * (len(lines) + 1) + 0x100
    pc = 0x2000000
    for f, lines in funcs.items():
        out.append(f + ":")
        for ln in lines + ["rts"]:
            raw, text = ln if isinstance(ln, tuple) else ("00 00 00 00", ln)
            for name, a in at.items():
                text = text.replace(f"<{name}>", f"<{name} : {a:x} >")
            out.append(f" {pc:x}:    {raw} \t{text}")
            pc += len(raw.split())
        pc = at[f] + 4 * (len(lines) + 1) + 0x100 if f != list(funcs)[-1] else pc
    return "\n".join(out) + "\n"


FUNC, OBJECT, LOCAL = 0x12, 0x11, 0x0        # (st_info: global func / global object / local NOTYPE)


def elf32(sections, syms):
    """{name: (addr, bytes)} and [(name, value, size, info, section)] -> a minimal ELF32 little-endian image
    (the sections given, .symtab, .strtab, .shstrtab); syms None leaves out .symtab and .strtab"""
    secs = [{"name": "", "type": 0, "flags": 0, "addr": 0, "data": b"", "link": 0, "info": 0, "align": 0,
             "entsize": 0}]
    index = {}
    for name, (addr, data) in sections.items():
        index[name] = len(secs)
        secs.append({"name": name, "type": 1, "flags": 6, "addr": addr, "data": bytes(data), "link": 0,
                     "info": 0, "align": 4, "entsize": 0})
    if syms is not None:
        strtab = bytearray(b"\0")
        str_off = {}
        for name, *_ in syms:
            if name not in str_off:
                str_off[name] = len(strtab)
                strtab += name.encode() + b"\0"
        symtab_idx = len(secs)
        secs.append({"name": ".symtab", "type": 2, "flags": 0, "addr": 0, "data": None, "link": symtab_idx + 1,
                     "info": 1, "align": 4, "entsize": 16})
        secs.append({"name": ".strtab", "type": 3, "flags": 0, "addr": 0, "data": bytes(strtab), "link": 0,
                     "info": 0, "align": 1, "entsize": 0})
        out = bytearray(16)
        for name, value, size, info, section in syms:
            out += struct.pack("<IIIBBH", str_off[name], value, size, info, 0, index.get(section, 0))
        secs[symtab_idx]["data"] = bytes(out)
    names = [s["name"] for s in secs] + [".shstrtab"]
    shstr, nameoff = bytearray(b"\0"), {}
    for n in names:
        if n not in nameoff:
            nameoff[n] = len(shstr)
            shstr += n.encode() + b"\0"
    for s in secs:
        s["nameoff"] = nameoff[s["name"]]
    secs.append({"name": ".shstrtab", "nameoff": nameoff[".shstrtab"], "type": 3, "flags": 0, "addr": 0,
                 "data": bytes(shstr), "link": 0, "info": 0, "align": 1, "entsize": 0})
    body, off = bytearray(), 52
    for s in secs:
        pad = -off % 4
        body += b"\0" * pad
        off += pad
        s["off"] = off
        body += s["data"]
        off += len(s["data"])
    pad = -off % 4
    body += b"\0" * pad
    off += pad
    shoff = off
    sh = b"".join(struct.pack("<IIIIIIIIII", s["nameoff"], s["type"], s["flags"], s["addr"], s["off"],
                              len(s["data"]), s["link"], s["info"], s["align"], s["entsize"]) for s in secs)
    eh = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01" + b"\0" * 9, 2, 0, 1, 0, 0, shoff, 0, 52,
                     0, 0, 40, len(secs), len(secs) - 1)
    return bytes(eh + body + sh)


def label_addr(d, label):
    """the first instruction's address after a function label in dis's text"""
    lines = d.splitlines()
    for i, ln in enumerate(lines):
        if ln.strip() == label + ":":
            for nxt in lines[i + 1:]:
                m = sd.INS.match(nxt)
                if m:
                    return int(m.group(1), 16)
    raise AssertionError(f"no label {label}")


def layout_of(d, tables=(), objects=(), words=(), labels=()):
    """a layout dict (sections, bytes, funcs, objects, tables, labels) from dis's instruction lines and labels:
    tables [(name, start)], objects [(name, start, size)], words [(address, 32-bit value)], labels [address]"""
    sections, raw, funcs, fn, sec = {}, [], [], None, ".text"
    for ln in d.splitlines():
        h = re.match(r"Disassembly of section (\S+):", ln)
        if h:
            sec = h.group(1)
            continue
        fm = sd.FN.match(ln)
        if fm:
            fn = [sec, fm.group(1), None, None]
            funcs.append(fn)
            continue
        m = sd.INS.match(ln)
        if not m:
            continue
        a = int(m.group(1), 16)
        b = bytes(int(x, 16) for x in m.group(2).split())
        raw.append((sec, a, b))
        if sec not in sections:
            sections[sec] = [a, a]
        sections[sec][0] = min(sections[sec][0], a)
        sections[sec][1] = max(sections[sec][1], a + len(b))
        if fn and fn[0] == sec:
            if fn[2] is None:
                fn[2] = a
            fn[3] = a + len(b)
    data = {}
    for name, (lo, hi) in sections.items():
        buf = bytearray(hi - lo)
        data[name] = buf
    for name, a, b in raw:
        lo = sections[name][0]
        data[name][a - lo:a - lo + len(b)] = b

    def sec_of(addr):
        for name, (lo, hi) in sections.items():
            if lo <= addr < hi:
                return name
        raise AssertionError(f"address {addr:x} is in no section")
    for addr, value in words:
        name = sec_of(addr)
        lo = sections[name][0]
        data[name][addr - lo:addr - lo + 4] = value.to_bytes(4, "little")
    funcs_out = sorted((s, st, en, nm) for s, nm, st, en in funcs)
    objects_out = sorted((sec_of(st), st, st + sz, nm) for nm, st, sz in objects)
    tables_out = sorted((sec_of(st), st, nm) for nm, st in tables)
    labs = {(s, st) for s, st, en, nm in funcs_out} | {(s, st) for s, st, en, nm in objects_out}
    labs |= {(s, st) for s, st, nm in tables_out} | {(sec_of(a), a) for a in labels}
    return {
        "sections": {name: (lo, hi) for name, (lo, hi) in sections.items()},
        "bytes": {name: (sections[name][0], bytes(buf)) for name, buf in data.items()},
        "funcs": funcs_out,
        "objects": objects_out,
        "tables": tables_out,
        "labels": sorted(labs),
    }



def elf_layout_of(img):
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / "t.elf"
        p.write_bytes(img)
        return sd.elf_layout(p)


text, ram = b"\x11" * 0x80, b"\x22" * 8
L = elf_layout_of(elf32({".text": (0x2000000, text), ".ram_text": (0x1C00000, ram)},
                    [("f", 0x2000000, 0x18, FUNC, ".text"),
                     (".Lswitch.table.x", 0x2000020, 0x10, OBJECT, ".text"),
                     (".Ljta0", 0x2000040, 0x0, LOCAL, ".text"),
                     (".Ljta0", 0x2000060, 0x0, LOCAL, ".text")]))
check("elf_layout: both executable sections and their bytes",
      L["sections"] == {".text": (0x2000000, 0x2000080), ".ram_text": (0x1C00000, 0x1C00008)}
      and L["bytes"][".text"] == (0x2000000, text) and L["bytes"][".ram_text"] == (0x1C00000, ram))
check("elf_layout: a FUNC's end from its size", L["funcs"] == [(".text", 0x2000000, 0x2000018, "f")])
check("elf_layout: an OBJECT's exact range",
      L["objects"] == [(".text", 0x2000020, 0x2000030, ".Lswitch.table.x")])
check("elf_layout: two .Ljta0 tables at different addresses both kept, names repeated",
      L["tables"] == [(".text", 0x2000040, ".Ljta0"), (".text", 0x2000060, ".Ljta0")])
L = elf_layout_of(elf32({".text": (0x2000000, text)},
                    [(".Ljta0", 0x2000040, 0x0, LOCAL, ".text"), (".Ljta0", 0x2000040, 0x0, LOCAL, ".text")]))
check("elf_layout: a .Ljta* symbol at one address twice is one table",
      L["tables"] == [(".text", 0x2000040, ".Ljta0")])
try:
    elf_layout_of(elf32({".text": (0x2000000, text)}, None))
    ok = False
except sd.TableError:
    ok = True
check("elf_layout: an image without .symtab raises TableError", ok)

ISR = ["[--sp] = {psr, rets, reti}", "[--sp] = {r3-r0}"]
BASE = {
    "_start": ["call 4 <main>"],
    "main": ["[--sp] = {rets, r7-r4}", "sp += -100", "call 4 <ui>", "call 4 <deep>"],
    "ui": ["[--sp] = {rets}", "sp += -40"],
    "deep": ["[--sp] = {rets, r4}", "sp += -1000", "goto 4 <leaf>"],
    "leaf": ["sp += -12"],
    "isr_ble_event": ISR + ["call 4 <ble_irq>"], "ble_irq": ["[--sp] = {rets}", "sp += -200"],
    "isr_alnk0": ISR + ["call 4 <audio>"], "audio": ["[--sp] = {rets, r15-r4}", "sp += -300"],
    "isr_timer5": ISR + ["call 4 <tick>"], "tick": ["sp += -20"],
    "isr_bti_bt": ISR + ["call 4 <bti>"], "bti": ["sp += -8"],
    "fm1_fatal_stubs": ["[--sp] = {rets}", "call 4 <fault>"], "fault": ["[--sp] = {rets}", "sp += -500"],
}
r = sd.analyse(dis(BASE), set())
check("main: 20 + 100 (main), 8 + 1000 (deep, a tail call to leaf), 12: 1,140 B, the path to leaf",
      r["main"] == (1140, ["_start", "main", "deep", "leaf"]))
check("interrupts nested (a stub 28 B): 28 + 204, + 28 + 352, + 28 + 20, + 28 + 8, + 8 + 500 (fault): 1,204 B",
      r["irq_total"] == 1204 and [x[1] for x in r["irq"]] == [232, 380, 48, 36, 508])
# the render's soft interrupts (device/main_fm1.c ring_soft, at the radio's priority 2): level 2 is the deepest of
# BLE's and theirs, so a deeper render moves the figure (28 + 52 + 900 = 980 against BLE's 232)
for soft in ("isr_soft0", "isr_soft7"):
    r = sd.analyse(dis(dict(BASE, **{soft: ISR + ["call 4 <render>"],
                                     "render": ["[--sp] = {rets, r15-r4}", "sp += -900"]})), set())
    check(f"{soft} deeper than BLE: level 2 is the render's 980 B, the total 1,204 - 232 + 980",
          r["irq"][0][1] == 980 and r["irq_total"] == 1204 - 232 + 980)
t = dict(BASE, deep=["[--sp] = {rets, r4}", ("01 01", "tbh [r1]"), ("06 00", "<unknown instruction>"),
                      ("02 00", "<unknown instruction>"), ("04 00", "<unknown instruction>"), "sp += -1000"])
r = sd.analyse(dis(t), set())
check("a 'tbh' table is data up to its nearest target: its halfwords are no instructions, the code after it is",
      r["main"][0] == 20 + 100 + 8 + 1000 and not sd.STRADDLE)
t = dict(BASE, deep=["[--sp] = {rets, r4}", "r13 = r7 & 0x3", "r2 = r13", ("01 01", "tbb [r2]"),
                     ("18 0a 12 00", "<unknown instruction>"), "call 4 <hook>", "sp += -1000"],
         hook=["sp += -64"])
r = sd.analyse(dis(t), set())
check("a 'tbb' bounded by a mask (rN = rM & 0x3): four entries, the code after the table followed (20 + 100 + 8 + 64 "
      "+ 1000)", r["main"][0] == 1192 and not sd.STRADDLE)
# (ours) the same mask with its index spilled to the frame and reloaded before the table, as LLVM did in RESON-8's
# draw_page on 2026-12-05 ("r0 = r11 & 0x3", "[sp+140] = r0", ..., "r2 = [sp+140]", "tbb [r2]")
t = dict(BASE, deep=["[--sp] = {rets, r4}", "sp += -1000", "r0 = r11 & 0x3", "[sp+140] = r0", "r0 = [sp+128]",
                     "r2 = [sp+140]", ("01 01", "tbb [r2]"), ("18 0a 12 00", "<unknown instruction>"),
                     "call 4 <hook>"], hook=["sp += -64"])
r = sd.analyse(dis(t), set())
check("a 'tbb' bounded by a mask its index was spilled and reloaded after: four entries, the code after it followed",
      r["main"][0] == 1192 and not sd.STRADDLE)
fn = {"defs": {"r2": "r2 = [sp+140]"}, "slots": {140: "r0 = r11 & 0x3"}}
check("table_entries: a reload of a slot a mask was stored to: four", sd.table_entries(fn, "r2") == 4)
check("table_entries: a reload of a slot nothing was stored to: none",
      sd.table_entries({"defs": {"r2": "r2 = [sp+144]"}, "slots": {140: "r0 = r11 & 0x3"}}, "r2") is None)
check("table_entries: a reload of a slot written by something unknown: none",
      sd.table_entries({"defs": {"r2": "r2 = [sp+140]"}, "slots": {140: ""}}, "r2") is None)
for what, mid in (("another value stored over it", ["r5 = [r6+4]", "[sp+140] = r5"]),
                  ("a byte stored into it", ["b[sp+141] = r5"]),
                  ("a word stored across it", ["[sp+138] = r5"]),
                  ("the stack pointer moved", ["sp += -16"]),
                  ("a push", ["[--sp] = {r4-r5}"])):
    t = dict(BASE, deep=["[--sp] = {rets, r4}", "sp += -1000", "r0 = r11 & 0x3", "[sp+140] = r0"] + mid +
             ["r2 = [sp+140]", ("01 01", "tbb [r2]")])
    check(f"the slot forgotten when {what}: the reload not bounded by the mask stored before",
          sd.table_entries(sd.parse(dis(t))["deep"], "r2") is None)
t = dict(BASE, deep=["[--sp] = {rets, r4}", "sp += -1000", "r0 = r11 & 0x3", "[sp+140] = r0", "b[sp+144] = r5",
                     "[sp] = r6", "r2 = [sp+140]", ("01 01", "tbb [r2]")])
check("the slot kept across stores to other slots: four",
      sd.table_entries(sd.parse(dis(t))["deep"], "r2") == 4)
t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r3 > 1) goto 40 <deep+0x30 : TGT >", "r9 = 1 <deep+0x14 : TAB >",
                      "r3 = [r9+r3<<2]", "goto r3", ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                      "sp += -1000"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r3")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", f"{ts:x}").replace("TGT", f"{ts + 8:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ds), (ts + 4, ds)])
r = sd.analyse(d, set(), None, None, L)
check("a table of words a 'goto r' reads (r9 = the table just after it, 'if (r3 > 1)': 2 words) is data, the code after it"
      " is code", r["main"][0] == 20 + 100 + 8 + 1000)
# the native disassembly (build.py llvm_disassembly) prints the table's base as a plain immediate, no symbol: the same
# table, its index copied before the load (action_run's: "if (r0 > 82)", r2 = r4 = r0, "r2 = [r3+r2<<2]")
t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r0 > 1) goto 40 <deep+0x30 : TGT >", "r4 = r0", "r2 = r4",
                      "r3 = TAB <immediate>", "r2 = [r3+r2<<2]", "goto r2", ("82 90 07 02", "sp += -448"),
                      ("82 90 07 02", "sp += -448"), "sp += -1000"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r2")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 8:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ds), (ts + 4, ds)])
r = sd.analyse(d, set(), None, None, L)
check("the same table with its base as the native 'rN = V <immediate>': data too", r["main"][0] == 20 + 100 + 8 + 1000)
# (ours) the RAM code's section after the flash's and below it (.ram_text at 0x1c00000): the flash's last table's reach
# ends with its own section. Before, every function there read as empty (RESON-8's CPU1 loop and voice path, 2026-12-09)
t["ui"] = ["[--sp] = {rets}", "sp += -40", "call 4 <ramfn : 1c00000 >"]
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r2")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 8:x}") + \
    "\nDisassembly of section .ram_text:\n\nramfn:\n 1c00000:    00 00 00 00 \tsp += -5000\n"
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ds), (ts + 4, ds)])
r = sd.analyse(d, set(), None, None, L)
check("a function in a section below the flash's, after a table of words in the flash: its frame read (20 + 100 + 44 + "
      "5000)", r["main"] == (5164, ["_start", "main", "ui", "ramfn"]))
# (RESON-8 2026-12-20, tp_info_par) a word table bounded by a mask before the indexed load overwrites its index
# ('r0 = r11 & 0x3', 'r0 = [r1+r0<<2]'): four entries, the first decoded as 'call r4' is data, the code after it code
t = dict(BASE, deep=["[--sp] = {rets, r4}", "r0 = r11 & 0x3", "r1 = TAB <immediate>",
                      "r0 = [r1+r0<<2]", "goto r0", ("c4 00 05 02", "call r4"), ("82 90 07 02", "sp += -448"),
                      ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"), "sp += -1000"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts))
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ts + 16), (ts + 4, ds), (ts + 8, ds), (ts + 12, ds)])
r = sd.analyse(d, set(), None, None, L)
check("a word table bounded by a mask before its load overwrites the index: four entries data, no indirect call, "
      "the code after it is code", r["main"][0] == 20 + 100 + 8 + 1000 and not sd.parse(d, L)["deep"]["indirect"])
t = dict(BASE, deep=["[--sp] = {rets, r4}", "sp += -16", "call 4 <deep>"])
r = sd.analyse(dis(t), set())
check("a recursion with no bound: listed, its cycle said", "deep" in r["notes"]["recursion"]
      and r["cycles"].get("deep") == ["deep", "deep"])
r = sd.analyse(dis(t), set(), None, {"deep": 5})
check("a recursion bounded to 5 levels: its frame 5 times (24 x 5)", r["main"][0] == 120 + 24 * 5 and
      not r["notes"]["recursion"])
cyc = {"_start": ["call 4 <a>"], "a": ["[--sp] = {rets}", "sp += -40", "call 4 <b>"],
       "b": ["[--sp] = {rets}", "sp += -50", "call 4 <a>"]}
r = sd.analyse(dis(cyc), set(), None, {"a": 2, "b": 2})
check("a cycle of two bounded by naming both (a -> b -> a): no recursion listed, both passes counted (2 x (44 + 54))",
      not r["notes"]["recursion"] and r["main"][0] == 2 * (44 + 54))
check("a query from inside the cycle is not cut short by the cache: b -> a -> b -> a, 2 x (54 + 44)",
      r["depth"]("b")[0] == 2 * (54 + 44))
cyc2 = dict(cyc, _start=["call 4 <c>", "call 4 <a>"], c=["[--sp] = {rets}", "sp += -10", "call 4 <b>"])
r = sd.analyse(dis(cyc2), set(), None, {"a": 2, "b": 2})
check("the cycle entered at b first (c > b > a > b > a: main 14 + 2 x (54 + 44)), then at a: both full",
      r["main"][0] == 14 + 2 * (54 + 44) and r["depth"]("a")[0] == 2 * (44 + 54))
# (RESON-8) a piece of code the machine outliner took out of a bounded cycle: its number changes with every build, so
# fm1.toml cannot name it. The cycle's own named functions bound it (the USB host's probe: a -> piece -> b -> a)
OUT = "OUTLINED_FUNCTION_698"
cyc3 = {"_start": ["call 4 <a>"], "a": ["[--sp] = {rets}", "sp += -40", f"call 4 <{OUT}>"],
        OUT: ["[--sp] = rets", "goto 4 <b>"], "b": ["[--sp] = {rets}", "sp += -50", "call 4 <a>"]}
r = sd.analyse(dis(cyc3), set(), None, {"a": 2, "b": 2})
check("an outlined piece in a bounded cycle: no recursion listed, its frame counted every pass (2 x (44 + 4 + 54))",
      not r["notes"]["recursion"] and r["main"][0] == 2 * (44 + 4 + 54))
check("the same from the piece itself: it is on the stack once more than a and b (3 x 4 + 2 x (54 + 44))",
      r["depth"](OUT)[0] == 3 * 4 + 2 * (54 + 44))
r = sd.analyse(dis(cyc3), set(), None, {"b": 2})
check("one bounded function in it is not enough while another has no bound: a is listed, the piece is not",
      r["notes"]["recursion"] == ["a"])
r = sd.analyse(dis(cyc3), set())
check("an outlined piece in a cycle nothing bounds: listed", bool(r["notes"]["recursion"]))
both = {"_start": ["call 4 <a>"], "a": ["[--sp] = {rets}", f"call 4 <{OUT}>"],
        OUT: ["[--sp] = rets", "call 4 <OUTLINED_FUNCTION_2_5>", "call 4 <a>"],
        "OUTLINED_FUNCTION_2_5": ["[--sp] = rets", f"call 4 <{OUT}>"]}
r = sd.analyse(dis(both), set(), None, {"a": 2})
check("a cycle of outlined pieces alone: listed, whatever is bounded above it or beside it",
      OUT in r["notes"]["recursion"])
self_ = {"_start": ["call 4 <a>"], "a": ["[--sp] = {rets}", f"call 4 <{OUT}>"], OUT: ["[--sp] = rets", f"call 4 <{OUT}>"]}
r = sd.analyse(dis(self_), set(), None, {"a": 2})
check("an outlined piece that calls itself: listed", r["notes"]["recursion"] == [OUT])
r = sd.analyse(dis({k.replace(OUT, "piece"): [x.replace(OUT, "piece") for x in v] for k, v in cyc3.items()}), set(), None,
               {"a": 2, "b": 2})
check("a source function in the same place still needs its own bound", r["notes"]["recursion"] == ["piece"])
t = dict(BASE, main=BASE["main"] + ["call 4 <.LBB9_3 : 2000010 >", "call 4 <gone : 3000000 >"])
r = sd.analyse(dis(t), set())
check("a call to no function: a local label is only noted, a named one is unresolved (the build fails on it)",
      r["notes"]["unresolved"] == ["main -> gone"] and "main -> .LBB9_3" in r["notes"]["unknown"])
t = dict(BASE, main=BASE["main"] + ["sp = r3"])
check("sp moved by a register: listed (var)", "main" in sd.analyse(dis(t), set())["notes"]["var"])
dup = {"_start": ["call 4 <main>"], "main": ["[--sp] = {rets}", "call 4 <f#2>"], "f": ["sp += -4000"], "f#2": ["sp += -8"]}
d = dis(dup).replace("f#2", "f")          # (objdump names both "f", the call by its address)
r = sd.analyse(d, set())
check("two static functions of one name: the call reaches the one at its address (8 B, not 4,000)", r["main"][0] == 12)

# ---- the indirect calls (stack_ir.py), each kind of flow
IR = """
%struct.ops = type { i32, ptr }
@TAB = internal constant %struct.ops { i32 1, ptr @hook_a }
@cb = internal global ptr null
@ARR = internal constant [2 x ptr] [ptr @arr_a, ptr @arr_b]
define void @hook_a(i32 %0) {
  ret void
}
define void @hook_b(i32 %0) {
  ret void
}
define void @hook_c(i32 %0) {
  ret void
}
define void @arr_a(i32 %0) {
  ret void
}
define void @arr_b(i32 %0) {
  ret void
}
define void @big(i32 %0) {
  ret void
}
define void @via_field(ptr %0) {
  %2 = getelementptr inbounds nuw i8, ptr %0, i32 4
  %3 = load ptr, ptr %2, align 4, !tbaa !10
  call void %3(i32 noundef 1)
  ret void
}
define void @set_cb() {
  store ptr @hook_b, ptr @cb, align 4, !tbaa !20
  ret void
}
define void @via_global() {
  %1 = load ptr, ptr @cb, align 4, !tbaa !20
  call void %1(i32 noundef 2)
  ret void
}
define void @far() {
  %1 = alloca ptr, align 4
  store volatile ptr @hook_c, ptr %1, align 4, !tbaa !20
  %2 = load volatile ptr, ptr %1, align 4, !tbaa !20
  call void %2(i32 noundef 3)
  ret void
}
define void @run(ptr %0) {
  call void %0(i32 noundef 4)
  ret void
}
define void @runner() {
  call void @run(ptr noundef @big)
  ret void
}
define void @each(ptr %0) {
  %2 = load ptr, ptr %0, align 4, !tbaa !20
  call void %2(i32 noundef 5)
  ret void
}
define void @each_caller() {
  call void @each(ptr noundef @ARR)
  ret void
}
define void @lost(ptr %0) {
  %2 = inttoptr i32 1234 to ptr
  call void %2(i32 noundef 6)
  ret void
}
!10 = !{!11, !12, i64 4}
!11 = !{!"ops", !13, i64 0, !12, i64 4}
!12 = !{!"any pointer", !14, i64 0}
!13 = !{!"int", !14, i64 0}
!14 = !{!"omnipotent char", !15, i64 0}
!15 = !{!"Simple C/C++ TBAA"}
!20 = !{!12, !12, i64 0}
"""
tg, st = sd.stack_ir.targets([IR])
check("a struct's field (TBAA ops+4, the initializer's field at 4): hook_a only", tg.get("via_field") == {"hook_a"})
check("a global (stored into cb): hook_b only", tg.get("via_global") == {"hook_b"})
check("a local (the far call's volatile pointer): hook_c only", tg.get("far") == {"hook_c"})
check("a parameter (run's, the caller's @big): big only", tg.get("run") == {"big"})
check("the memory a parameter points to (each's, the caller's @ARR): arr_a and arr_b",
      tg.get("each") == {"arr_a", "arr_b"})
check("a callee not followed (inttoptr): every function whose address is taken, of its signature, said",
      tg.get("lost", set()) >= {"hook_a", "hook_b", "hook_c", "arr_a", "arr_b", "big"} and st["any"] == 1)
# (ours) a function with no body in any unit (assembly), its address stored: a call through the pointer reaches it
tg, st = sd.stack_ir.targets([IR.replace("define void @set_cb() {", "declare void @asm_cb(i32)\ndefine void @set_cb() {\n"
                                         "  store ptr @asm_cb, ptr @cb, align 4, !tbaa !20")])
check("a declared function (assembly) stored into cb: reached as hook_b is", tg.get("via_global") == {"hook_b", "asm_cb"})

# ---- tools/build.py: the stacks of fm1.toml in the linker script
build.OUT = Path(__file__).resolve().parent / "build" / "stack_depth_test"
build.OUT.mkdir(parents=True, exist_ok=True)
build.WIFI = False
build.CONF = {"main_stack": 6656, "irq_stack": 6400, "ram_layout": "packed"}
out = build.stack_script(ROOT / "device" / "app_packed.ld").read_text()
g1 = 0x01C7C000 - 6400 - 256
g0 = g1 - 6656 - 256
check("main_stack 6656 / irq_stack 6400: the bands and tops moved, SRAM up to the first band",
      f"_guard0 = {g0:#010x}; _ustack_lo = {g0 + 256:#010x}; _ustack_top = {g1:#010x};" in out
      and f"_guard1 = {g1:#010x}; _sstack_lo = {g1 + 256:#010x}; _sstack_top = 0x01c7c000;" in out
      and f"LENGTH = {g0 - 0x01C00000:#x}" in out and build.memory_regions(out)["SRAM"] == (0x01C00000, g0 - 0x01C00000))
for bad in ({"main_stack": 1000}, {"irq_stack": 8192}, {"main_stack": 6600},
            {"main_stack": 6656}, {"main_stack": 6656, "ram_layout": "fixed"}):
    build.CONF = bad
    try:
        build.stacks()
        ok = False
    except SystemExit:
        ok = True
    check(f"fm1.toml {bad}: refused (a multiple of 256, within the defaults; other sizes only on the packed SRAM)", ok)
build.CONF = {"ram_layout": "tight"}
try:
    build.ram_packed()
    ok = False
except SystemExit:
    ok = True
check("fm1.toml ram_layout = \"tight\": refused (\"fixed\" or \"packed\")", ok)
build.CONF = {}
check("no ram_layout: the fixed regions (device/app.ld)", build.ram_packed() is False)
check("no main_stack / irq_stack: app.ld's own (24,320 and 7,936)", build.stacks() == build.STACKS == (24320, 7936))
check("the margin: 25 % or 1 KiB, the larger (8,000 B -> 10,000; 2,000 -> 3,024)",
      sd.need(8000) == 10000 and sd.need(2000) == 3024)

# ---- the ELF data map: word-table spans, OBJECTs and the proofs as cross-checks
def table_err(fn):
    try:
        fn()
    except sd.TableError:
        return True
    except Exception as e:                         # noqa: BLE001
        print("        unexpected", type(e).__name__, e)
        return False
    return False


t = dict(BASE, deep=["[--sp] = {rets, r4}", "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "call r4"), ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts))
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, end) for k in range(4)])
r = sd.analyse(d, set(), None, None, L)
check("tp_info_par's shape with no bound proof: the map alone ends the table at the code after, no indirect call",
      r["main"][0] == 168 and not sd.parse(d, L)["deep"]["indirect"])

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "call r4"), ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts)).replace("TGT", f"{end:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
r = sd.analyse(d, set(), None, None, L)
check("draw_page's shape: a conditional branch to the unlabeled code at .Ljta2+0x10 ends the table there",
      r["main"][0] == 168 and not sd.parse(d, L)["deep"]["indirect"])

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <target: TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "call r4"), ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts)).replace("TGT", f"{end:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
r = sd.analyse(d, set(), None, None, L)
check("a branch in the native '<target: %08x >' annotation is a boundary too", r["main"][0] == 168)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "sp += -64"), ("de ad be ef", "sp += -32"),
                     ("de ad be ef", "if (r0 == 0) goto 4 <deep+0x08 : BACK >"),
                     ("de ad be ef", "sp += -40")])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 16:x}").replace("BACK", f"{ts + 8:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(6)])
r = sd.analyse(d, set(), None, None, L)
check("backward-target fixpoint: code at +0x10 branches to +0x08 inside the provisional span, ending it at +0x08",
      r["main"][0] == 20 + 100 + 8 + 64 + 32 + 40)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "sp += -9999"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts)).replace("TGT", f"{end:x}")
L = layout_of(d, tables=[(".Ljta0", ts)],
              words=[(ts + 4 * k, ds) for k in range(4)] + [(ts + 16, ts + 8)])
r = sd.analyse(d, set(), None, None, L)
check("a code word after a table whose value lands inside the table does not shorten the table",
      r["main"][0] == 168)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 1) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts)).replace("TGT", f"{end:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
r = sd.analyse(d, set(), None, None, L)
check("an if (rN > K) proof on a register other than the index counts as no proof, not a mismatch",
      r["main"][0] == 168)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 6:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
sd.STRADDLE.clear()
r = sd.analyse(d, set(), None, None, L)
check("a table whose end does not fall on an instruction line is reported as tables' ends (STRADDLE)",
      any(x.startswith("deep ") for x in sd.STRADDLE))
sd.STRADDLE.clear()

t = dict(BASE, deep=["[--sp] = {rets, r4}", "r13 = r7 & 0x7", "r2 = r13", ("01 01", "tbb [r2]"),
                     ("18 0a 12 00", "<unknown instruction>"), "call 4 <hook>", "sp += -1000",
                     "goto 4 <deep+0x90 : TGT >"], hook=["sp += -64"])
d = dis(t)
tat = int(next(ln for ln in d.splitlines() if ln.endswith("tbb [r2]")).split(":")[0], 16)
st = tat + 2
d = d.replace("TGT", f"{st + 4:x}")
r = sd.analyse(d, set())
check("a tbb table's end is capped by the nearest branch target after its start (the code at +4 is parsed)",
      r["main"][0] == 20 + 100 + 8 + 1000 + 64)

# ---- the layout's fail-closed errors
d = dis(BASE)
ds = label_addr(d, "deep")
L = layout_of(d)
L["objects"].append((".text", ds + 4, ds + 0x0C, ".Lswitch.table.x"))
check("an OBJECT overlapping a FUNC is a TableError", table_err(lambda: sd.parse(d, L)))
L = layout_of(d, tables=[(".Ljta0", ds)])
check("a .Ljta* label sharing a FUNC's address is a TableError", table_err(lambda: sd.parse(d, L)))
addr = ds + 4
L = layout_of(d, tables=[(".Ljta0", addr)], objects=[(".Lswitch.table.x", addr, 0)])
check("a .Ljta* label sharing an OBJECT's address is a TableError", table_err(lambda: sd.parse(d, L)))
L = layout_of(d)
f0 = L["funcs"][0]
gap = f0[2] + 16
L["tables"].append((f0[0], gap, ".Ljta0"))
check("a .Ljta* table not enclosed by a function is a TableError", table_err(lambda: sd.parse(d, L)))
L = layout_of(d)
L["funcs"].append((f0[0], gap, gap, "zero_sized"))
L["tables"].append((f0[0], gap, ".Ljta0"))
check("a .Ljta* table inside a zero-size FUNC is a TableError", table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
end = ts + 16
d = d.replace("TAB", str(ts)).replace("TGT", f"{end:x}")
L = layout_of(d, tables=[(".Ljta0", ts)],
              words=[(ts, 0x9000000)] + [(ts + 4 * k, ds) for k in range(1, 4)])
check("an entry word outside its own function is a TableError", table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT1 >",
                     "r1 = TAB1 <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     "sp += -40", "r2 = TAB2 <immediate>", "r3 = [r2+r3<<2]", "goto r3",
                     ("de ad be ef", "<unknown>"), "sp += -8"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts1, ts2, ds = at + 4, at + 4 + 0x20, label_addr(d, "deep")
d = d.replace("TAB1", str(ts1)).replace("TAB2", str(ts2)).replace("TGT1", f"{ts1 + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts1), (".Ljta1", ts2)],
              words=[(ts1, ts2)] + [(ts1 + 4 * k, ds) for k in range(1, 4)] + [(ts2, ts2 + 4)])
check("an entry word pointing into another table's span is a TableError", table_err(lambda: sd.parse(d, L)))

d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts1, ts2, ds = at + 4, at + 4 + 0x20, label_addr(d, "deep")
d = d.replace("TAB1", str(ts1)).replace("TAB2", str(ts2)).replace("TGT1", f"{ts1 + 16:x}")
L = layout_of(d, words=[(ts1, ds), (ts1 + 4, ds), (ts1 + 8, ds), (ts1 + 12, ds)])
check("a word-table base with no .Ljta* label is a TableError", table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TGT", f"{ts + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
check("a word-table load with no base constant in the history is a TableError", table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r3 > 1) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r3 = [r1+r3<<2]", "goto r3",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"),
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r3")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
check("an if (rI > N) proof whose 4*n disagrees with the map is a TableError", table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r0 = r11 & 0x3", "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>"), "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 8:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ds), (ts + 4, ds)])
check("a masked_entries proof whose 4*n disagrees with the map is a TableError",
      table_err(lambda: sd.parse(d, L)))
# (ours) the same registers above a return belong to another path: the block after '{pc, r4} = [sp++]' is reached by a
# branch, so a mask or a bound there is no proof of the table's length (the main loop's input code, 'r0 = r13 & 0x1'
# before a return, then a switch of 27 on r0)
for what, above in (("mask", ["r0 = r13 & 0x1", "b[r12+4] = r0"]),
                    ("bound", ["if (r0 > 2) goto 40 <deep+0x50 : TGT >", "b[r12+4] = r1"])):
    t = dict(BASE, deep=["[--sp] = {rets, r4}", *above, "{pc, r4} = [sp++]",
                         "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                         *[("de ad be ef", "<unknown>")] * 4, "sp += -40"])
    d = dis(t)
    at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
    ts, ds = at + 4, label_addr(d, "deep")
    d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 16:x}")
    L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
    check(f"a {what} above a return is no proof of the table after it", not table_err(lambda: sd.parse(d, L)))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("de ad be ef", "<unknown>"), ("de ad be ef", "<unknown>")])
check("a table word met with layout=None is a TableError", table_err(lambda: sd.parse(dis(t))))

# ---- review follow-ups: label limits, scan alignment, proof order, self-target caps
L = elf_layout_of(elf32({".text": (0x2000000, text)},
                    [("f", 0x2000000, 0x18, FUNC, ".text"),
                     (".LBB0_1", 0x2000030, 0x0, LOCAL, ".text")]))
check("elf_layout keeps every code label address in labels", (".text", 0x2000030) in L.get("labels", []))

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     ("de ad be ef", "sp += -40"), "sp += -20",
                     "if (r0 == 0) goto 2 <deep+0x50 : BACK >"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 24:x}").replace("BACK", f"{ts + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts)],
              words=[(ts + 4 * k, ts + 24) for k in range(4)] + [(ts + 16, ts + 8)])
r = sd.analyse(d, set(), None, None, L)
check("a code word after a table pointing into it does not shorten the table (backward branch sets the end)",
      r["main"][0] == 20 + 100 + 8 + 40 + 20)

# (the odd entry's own table: a branch before it supplies the end)
t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r5 > 2) goto 40 <deep+0x50 : TGT >",
                     "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts, ds + 1)] + [(ts + 4 * k, ds) for k in range(1, 4)])
check("an odd table entry value is a TableError", table_err(lambda: sd.parse(d, L)))
t = dict(BASE, deep=["[--sp] = {rets, r4}", "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts))
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)], labels=[ts + 16])
r = sd.analyse(d, set(), None, None, L)
check("the next code label limits a word table before branch targets",
      r["main"][0] == 20 + 100 + 8 + 40)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "if (r0 > 1) goto 40 <deep+0x50 : TGT >",
                     "r0 = r1", "r1 = TAB <immediate>", "r0 = [r1+r0<<2]", "goto r0",
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     ("82 90 07 02", "sp += -448"), ("82 90 07 02", "sp += -448"),
                     "sp += -40"])
d = dis(t)
at = int(next(ln for ln in d.splitlines() if ln.endswith("goto r0")).split(":")[0], 16)
ts, ds = at + 4, label_addr(d, "deep")
d = d.replace("TAB", str(ts)).replace("TGT", f"{ts + 16:x}")
L = layout_of(d, tables=[(".Ljta0", ts)], words=[(ts + 4 * k, ds) for k in range(4)])
r = sd.analyse(d, set(), None, None, L)
check("an if proof before the index register was redefined is no proof", r["main"][0] == 20 + 100 + 8 + 40)

t = dict(BASE, deep=["[--sp] = {rets, r4}", "r13 = r7 & 0x7", "r2 = r13", ("01 01", "tbb [r2]"),
                     ("04 00 04 00", "if (r0 == 0) goto 2 <deep+0x50 : INSIDE >"),
                     ("04 00 04 00", "<unknown>"), "sp += -40"])
d = dis(t)
tat = int(next(ln for ln in d.splitlines() if ln.endswith("tbb [r2]")).split(":")[0], 16)
st = tat + 2
d = d.replace("INSIDE", f"{st + 2:x}")
sd.STRADDLE.clear()
r = sd.analyse(d, set())
check("a branch decoded from inside a tbb table does not cap its own end",
      r["main"][0] == 20 + 100 + 8 + 40 and not sd.STRADDLE)
sd.STRADDLE.clear()

print(f"stack_depth_test: {'FAILED' if failed else 'passed'}")
sys.exit(1 if failed else 0)
