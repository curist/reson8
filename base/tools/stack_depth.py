#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Henri David
"""The static stack depth of CPU0's two stacks (device/app.ld: main, interrupts), from an app's disassembly
(objdump -d -mcpu=r3), its ELF and its units' optimised IR (build.py with fm1.toml stack_check: OUT/*.opt.ll): the
deepest call path's frames, for every root of each stack. tools/build.py checks the result against fm1.toml
main_stack / irq_stack.

  python3 tools/stack_depth.py DIS ELF --ir UNIT.opt.ll ... [--bound FUNC=N ...] [--fn FUNC ...] [--json OUT]

A function's frame: the registers it pushes ('[--sp] = {..}', 4 B each, a range rA-rB counted whole) and every
'sp += -N'. Any other change of sp ('sp = rN', 'sp += rN': a variable-length array, alloca) is listed ('var') and
fails the check. The tables after a 'tbb' / 'tbh' (a switch's) are data, read up to their nearest target (and the
count its bound check gives); an instruction decoded across a table's end is listed ('tables'' ends'), and fails it.
A path goes through:
  - a direct call ('call N <f : ..>', by its address: two static functions may share a name) and a tail call ('goto
    N <f : ..>' to another function's first address), both counted with the caller's whole frame on the stack;
  - an indirect call ('call rN', or 'goto rN' after no table load) to the functions stack_ir.py finds it can reach
    (the IR's flow of the functions' addresses: by field, global, local, parameter; each call's signature): a call
    that flow cannot follow reaches every function whose address the image holds, and is listed. A function with an
    indirect call and no IR (assembly) reaches all of them too;
  - a recursion: a function that calls itself, bounded by the source (BOUNDS, and --bound for the app's: its frame
    counted that many times), else unbounded: listed with its cycle, the path cut there; it fails the check. (ours) A
    piece the machine outliner made (OUTLINED: its number changes with every build, so no source can bound it) is
    bounded by the bounded functions its cycle goes through, and counted every pass; a cycle with none of them, or
    made of such pieces alone, is unbounded.
The roots:
  main stack (usp)        _start (crt0: sp = _ustack_top, then fm1_cstart and the main loop under it)
  interrupt stack (ssp)   the interrupts' stubs, nested at their worst: one handler of each priority level on top of
                          the one below (the hardware nests a higher level only; equal levels never nest):
                          BLE (2; 3 with dualcfg flat), the audio (3, alnk0), TIMER5 (4), the Classic radio (2 at rest,
                          5 in a run, the console's prio=1..6: a level of its own, counted on top of every other), and
                          the fault path (fm1_fatal_stubs: the exception at 7, the crash screen) on top of all of them.
The hardware pushes nothing itself on an interrupt (the stubs save psr, rets and reti: fm1_isr.S); an interrupt runs on
ssp, never on the main stack (crt0). No handler re-enables the interrupts below its own level (an assumption: not
checked here)."""
import argparse
import bisect
import json
import re
import struct
import sys

import stack_ir

FN = re.compile(r"^([A-Za-z_$][\w.$]*):\s*$")
INS = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")   # (an undecoded one: no tab before it)
PUSH = re.compile(r"\[--sp\] = \{([^}]*)\}")
PUSH1 = re.compile(r"\[--sp\] = (r\d+|rets|reti|retx|rete|psr|icfg)\b")
SPSUB = re.compile(r"^sp \+= -(\d+)$")
SPVAR = re.compile(r"^sp (?:[-+]?=) r\d+|^sp = r\d+")
CALL = re.compile(r"^call -?\d+ <([\w.$]+)(\+0x[0-9A-Fa-f]+)? : ([0-9a-f]+) >")
GOTO = re.compile(r"^goto -?\d+ <([\w.$]+)(\+0x[0-9A-Fa-f]+)? : ([0-9a-f]+) >")
CALLR = re.compile(r"^call r\d+")
GOTOR = re.compile(r"^goto r\d+")
REF = re.compile(r"<([A-Za-z_$][\w.$]*) : ([0-9a-f]+) >")
TABLE = re.compile(r"\[r\d+\+r\d+<<2\]|^tbh |^tbb ")
DEF = re.compile(r"^(r\d+) (?:[*/+\-&|^]|<<|>>)?=")     # (a register defined by this instruction)
MASK = re.compile(r"^(r\d+) = (r\d+) & (0x[0-9a-fA-F]+|\d+)$")   # (a switch's bound: rN = rM & K, K+1 entries)
COPY = re.compile(r"^(r\d+) = (r\d+)$")
SHL1 = re.compile(r"^(r\d+) = (r\d+) << 1$")            # (a tbh's index scale: the mask is on the source)
# (ours) a spilled index: the word stored to a frame slot and loaded back before the table ('[sp+140] = r0' ...
# 'r2 = [sp+140]'); any store into the slot (a byte, a half, a word across it) or a move of sp forgets it
SLOT_ST = re.compile(r"^([bh]?)\[sp(?:\+(\d+))?\] = (r\d+)$")
RELOAD = re.compile(r"^(r\d+) = \[sp(?:\+(\d+))?\]$")
SP_MOVE = re.compile(r"^sp [+-]?=|\[--sp\]|\[sp\+\+\]")

ISR_LEVELS = (                                     # (level, its handlers' stubs): one of each nested on the one below
    ("BLE / render (2)", ("isr_ble_event", "isr_ble_rx",   # (RESON-8: the render's soft interrupts, ring_soft, sit at
                          "isr_soft0", "isr_soft7")),     # the radio's priority: device/main_fm1.c RING_SOFT_PRIO)
    ("audio (3)", ("isr_alnk0",)),
    ("TIMER5 (4)", ("isr_timer5",)),
    ("Classic radio (2 / 5 / 1..6)", ("isr_bti_bt", "isr_bti_slot")),
    ("fault (7)", ("fm1_fatal_stubs",)),
)
MAIN_ROOTS = ("_start",)
# the recursions fm1-base's sources bound (levels at most, the first call counted): a function that calls itself
BOUNDS = {
    "sd_cmd": 2,                     # (device/sd.c: an ACMD sends CMD55 first, which is no ACMD)
    "fm1_ble_rf_exec": 2,            # (felucca-bsp chip/fm1_ble_rf.h: its sub-program only at depth 0)
    "uh_probe": 2,                   # (felucca-bsp chip/usb_host.c: a hub probes its ports at depth 1, and depth 1 probes no hub;
    "uh_hub_probe": 2,               #  the cycle uh_probe > uh_hub_probe > uh_hub_port_probe > uh_probe, entered at any of the three,
    "uh_hub_port_probe": 2,          #  a hot-plug at uh_hub_port_probe: one hub level at most)
}
OUTLINED = re.compile(r"^OUTLINED_FUNCTION_\d+(?:_\d+)*(?:#\d+)?$")   # (ours) code the compiler took out of its functions
MARGIN = (0.25, 1024)                # (a stack's size: the static worst and at least 25 % or 1 KiB, the larger)


def need(depth):
    """the bytes a stack needs for a static worst of depth: the margin on top"""
    return depth + max(int(depth * MARGIN[0] + 0.999), MARGIN[1])


def frame_of(text):
    """bytes one instruction pushes or reserves (0 none), -1: sp moved by a register (unbounded)"""
    m = PUSH.search(text)
    if m:
        n = 0
        for part in m.group(1).split(","):
            r = re.match(r"\s*r(\d+)-r(\d+)\s*$", part)
            n += 4 * (abs(int(r.group(1)) - int(r.group(2))) + 1) if r else 4
        return n
    if PUSH1.search(text):
        return 4
    m = SPSUB.match(text)
    if m:
        return int(m.group(1))
    if SPVAR.match(text):
        return -1
    return 0


STRADDLE = []                                      # (an instruction decoded across a table's end: the code after it unsure)


def table_entries(fn, reg):
    """how many entries a tbb's / tbh's table has when the compiler bounded its index with a mask instead of a test
    ('rN = rM & 0x3', four entries): following a copy, a tbh's '<< 1' and (ours) a spill to a frame slot and its reload
    back, four steps at most; None otherwise"""
    for _ in range(4):
        text = fn["defs"].get(reg)
        r = RELOAD.match(text or "")
        if r:                                     # (the slot's word: what defined the register stored there, then)
            text = fn.get("slots", {}).get(int(r.group(2) or 0))
        if not text:
            return None
        m = MASK.match(text)
        if m:
            k = int(m.group(3), 0)
            return k + 1 if k & (k + 1) == 0 else None   # (a mask's run of ones and nothing above it)
        m = COPY.match(text) or SHL1.match(text)
        if not m:
            return None
        reg = m.group(2)
    return None


WTAB = re.compile(r"^r(\d+) = \d+ <[\w.$]+(?:\+0x[0-9A-Fa-f]+)? : ([0-9a-f]+) >")
WTAB_IMM = re.compile(r"^r(\d+) = (\d+) <immediate>$")   # (the native disassembly's form: build.py llvm_disassembly)


def masked_entries(last, load, reg):
    """how many entries a word table has when the index was masked before the indexed load overwrote its register
    ('r0 = r11 & 0x3', 'r0 = [r1+r0<<2]'): follow copies before it, backwards through the last instructions, never
    past a return ('{pc, r15-r4} = [sp++]'): what stands above one does not run into the load. None without a proven
    mask"""
    seen, steps = False, 0
    for t in reversed(last):
        if not seen:
            if t == load:
                seen = True
            continue
        if re.match(r"^(?:if |goto |call |rts\b|\{pc\b)", t):
            return None
        d = DEF.match(t)
        if not d or d.group(1) != reg:
            continue
        m = MASK.match(t)
        if m:
            k = int(m.group(3), 0)
            return k + 1 if k & (k + 1) == 0 else None
        m = COPY.match(t) or SHL1.match(t)
        if not m or steps >= 4:
            return None
        reg, steps = m.group(2), steps + 1
    return None


WORD_LOAD = re.compile(r"\[r(\d+)\+r(\d+)<<2\]")
BRANCH_TARGET = re.compile(r"\b(?:call|goto)\s+-?\d+\s*<[^>]*:\s*([0-9a-fA-F]+)\s*>")
TARGET_ANN = re.compile(r"<target:\s*([0-9a-fA-F]+)\s*>")
IF_BOUND = re.compile(r"^if \(r(\d+) > (\d+)\)")


def _dis_lines(dis):
    out = []
    for ln in dis.splitlines():
        m = INS.match(ln)
        if m:
            out.append((int(m.group(1), 16), m.group(3).strip()))
    return out


def _merged(ranges):
    out = []
    for s, e in sorted((s, e) for s, e in ranges if e > s):
        if out and s <= out[-1][1]:
            out[-1] = (out[-1][0], max(out[-1][1], e))
        else:
            out.append((s, e))
    return out


def _range_tester(ranges):
    """a function telling whether an address lies in any of the ranges"""
    merged = _merged(ranges)
    starts = [s for s, _ in merged]

    def hit(a):
        i = bisect.bisect_right(starts, a) - 1
        return i >= 0 and a < merged[i][1]
    return hit


def _line_targets(text):
    return [int(m.group(1), 16) for m in BRANCH_TARGET.finditer(text)] + \
           [int(m.group(1), 16) for m in TARGET_ANN.finditer(text)]


def _branch_targets(lines, exclusions):
    """every absolute branch target decoded from instruction lines outside the excluded ranges"""
    hit = _range_tester(exclusions)
    targets = set()
    for a, text in lines:
        if hit(a):
            continue
        targets.update(_line_targets(text))
    return targets


def _branch_pairs(lines, exclusions):
    """sorted (target, source) pairs from instruction lines outside the excluded ranges"""
    hit = _range_tester(exclusions)
    pairs = set()
    for a, text in lines:
        if hit(a):
            continue
        for t in _line_targets(text):
            pairs.add((t, a))
    return sorted(pairs)


def _cap_target(st, end, pairs, targets):
    """the nearest target in (st, end) from a source outside [st, end), else end"""
    i, n = bisect.bisect_right(targets, st), len(pairs)
    while i < n and pairs[i][0] < end:
        t, src = pairs[i]
        if not (st <= src < end):
            return t
        i += 1
    return end


def _map_tables(dis, layout, lines=None):
    """validate the layout and bound each .Ljta* word table by its symbol, the branch targets and its entries:
    -> (spans [(start, end)], object ranges [(start, end)], final branch targets)"""
    for key in ("sections", "bytes", "funcs", "objects", "tables", "labels"):
        if key not in layout:
            raise TableError(f"the ELF layout has no {key}")
    sections, sec_bytes = layout["sections"], layout["bytes"]
    funcs, objects = list(layout["funcs"]), list(layout["objects"])
    table_names = {}
    for sec, st, nm in layout["tables"]:
        key = (sec, st)
        if key not in table_names or nm < table_names[key]:
            table_names[key] = nm
    tables = sorted((sec, st, nm) for (sec, st), nm in table_names.items())
    for osec, os, oe, onm in objects:
        for fsec, fs, fe, fnm in funcs:
            if osec == fsec and max(os, fs) < min(oe, fe):
                raise TableError(f"OBJECT {onm} overlaps FUNC {fnm}")
    for tsec, ts, tnm in tables:
        for fsec, fs, fe, fnm in funcs:
            if fsec == tsec and ts == fs:
                raise TableError(f"table {tnm} shares FUNC {fnm}'s address {ts:x}")
        for osec, os, oe, onm in objects:
            if osec == tsec and ts == os:
                raise TableError(f"table {tnm} shares OBJECT {onm}'s address {ts:x}")
    symbols = {}
    for sec, st in layout["labels"]:
        symbols.setdefault(sec, []).append(st)
    for sec, st, en, nm in funcs:
        symbols.setdefault(sec, []).append(st)
    for sec, st, en, nm in objects:
        symbols.setdefault(sec, []).append(st)
    for sec, st, nm in tables:
        symbols.setdefault(sec, []).append(st)
    funcs_by_sec = {}
    for f in funcs:
        funcs_by_sec.setdefault(f[0], []).append(f)
    infos = []
    for sec, st, nm in tables:
        if sec not in sections or sec not in sec_bytes:
            raise TableError(f"table {nm} at {st:x}: no executable section {sec}")
        sec_start, sec_end = sections[sec]
        owners = [f for f in funcs_by_sec.get(sec, []) if f[1] <= st < f[2]]
        if not owners:
            raise TableError(f"table {nm} at {st:x}: not enclosed by a function")
        owner = sorted(owners, key=lambda f: (f[1], -f[2]))[-1]
        nxt = next((x for x in sorted(symbols.get(sec, [])) if x > st), sec_end)
        limit = min(nxt, owner[2], sec_end)
        bstart, data = sec_bytes[sec]
        off = st - bstart
        if limit <= st or off < 0 or off + (limit - st) > len(data) or limit > sec_end:
            raise TableError(f"table {nm} at {st:x}: no room in {sec}")
        infos.append({"sec": sec, "start": st, "name": nm, "limit": limit, "fstart": owner[1],
                      "fend": owner[2], "fname": owner[3], "off": off, "data": data})
    lines = _dis_lines(dis) if lines is None else lines
    ends = {i: inf["limit"] for i, inf in enumerate(infos)}
    while True:
        before = dict(ends)
        spans = [(inf["start"], ends[i]) for i, inf in enumerate(infos)]
        exclusions = spans + [(o[1], o[2]) for o in objects]
        targets = sorted(_branch_targets(lines, exclusions))
        for i, inf in enumerate(infos):
            st, e = inf["start"], ends[i]
            j = bisect.bisect_right(targets, st)
            if j < len(targets) and targets[j] < e:
                e = targets[j]
            ends[i] = e
        for i, inf in enumerate(infos):
            st, e = inf["start"], ends[i]
            off, data, fstart, fend = inf["off"], inf["data"], inf["fstart"], inf["fend"]
            k = 0
            while st + 4 * k + 4 <= e:
                v = int.from_bytes(data[off + 4 * k:off + 4 * k + 4], "little")
                pos = st + 4 * k + 4
                if not (fstart <= v < fend) or v % 2:
                    break
                if st <= v < pos:
                    break
                if any(infos[j]["start"] <= v < ends[j] for j in range(len(infos)) if j != i):
                    break
                if v >= pos and v < e:
                    e = v
                k += 1
            ends[i] = e
        if ends == before:
            break
    spans = [(inf["start"], ends[i]) for i, inf in enumerate(infos)]
    ins_addrs = {a for a, _ in lines}
    for i, inf in enumerate(infos):
        st, e = inf["start"], ends[i]
        if e not in ins_addrs:
            STRADDLE.append(f"{inf['fname']} {e:x}")
            continue
        if st % 4 or (e - st) % 4:
            raise TableError(f"table {inf['name']} at {st:x}: end {e:x} is not on a word")
        off, data = inf["off"], inf["data"]
        for k in range((e - st) // 4):
            v = int.from_bytes(data[off + 4 * k:off + 4 * k + 4], "little")
            if v % 2:
                raise TableError(f"table {inf['name']} at {st:x}: entry {v:x} is not halfword-aligned")
            if not (inf["fstart"] <= v < inf["fend"]):
                raise TableError(f"table {inf['name']} at {st:x}: entry {v:x} outside {inf['fname']}")
            if any(s <= v < ee for s, ee in spans):
                raise TableError(f"table {inf['name']} at {st:x}: entry {v:x} points into a table")
    skip_ranges = spans + [(o[1], o[2]) for o in objects]
    return spans, [(o[1], o[2]) for o in objects], _branch_targets(lines, skip_ranges)


def _if_bound(hist, load, index_reg):
    """how many entries an 'if (rN > K)' bound gives when rN is the table's index register at that point,
    walking back from the load through copies; a proof on another or redefined register is no proof"""
    reg, seen = index_reg, False
    for t in reversed(hist):
        if not seen:
            if t == load:
                seen = True
            continue
        if re.match(r"^(?:goto |call |rts\b|\{pc\b)", t):
            return None
        m = IF_BOUND.match(t)
        if m:
            if f"r{m.group(1)}" == reg:
                return int(m.group(2)) + 1
            continue
        d = DEF.match(t)
        if not d or d.group(1) != reg:
            continue
        m = COPY.match(t) or SHL1.match(t)
        if not m:
            return None
        reg = m.group(2)
    return None


def _check_word_table(hist, load, layout, table_end):
    if layout is None:
        raise TableError("a word table read by goto r without an ELF layout")
    m = WORD_LOAD.search(load)
    base, index = m.group(1), m.group(2)
    start = None
    for t in reversed(hist):
        w, base_n = WTAB.match(t), 16
        if not w:
            w, base_n = WTAB_IMM.match(t), 10
        if w and w.group(1) == base:
            start = int(w.group(2), base_n)
            break
    if start is None:
        raise TableError(f"goto through [r{base}+r{index}<<2]: no base constant in the history")
    if start not in table_end:
        raise TableError(f"word-table base {start:x} has no .Ljta label")
    length = table_end[start] - start
    n = _if_bound(hist, load, f"r{index}")
    if n is not None and 4 * n != length:
        raise TableError(f"table at {start:x}: the if bound {4 * n} B disagrees with its {length} B")
    n = masked_entries(hist, load, f"r{index}")
    if n is not None and 4 * n != length:
        raise TableError(f"table at {start:x}: the masked entries {4 * n} B disagree with its {length} B")


def parse(dis, layout=None):
    """-> {name: {addr, frame, calls, indirect, refs, var}}; calls: (name, whole, addr) of each call and tail call"""
    lines = _dis_lines(dis)
    if layout is not None:
        spans, objects, _ = _map_tables(dis, layout, lines)
    else:
        spans, objects = [], []
    base_exclusions = spans + list(objects)
    skip = _range_tester(base_exclusions)
    table_end = {s: e for s, e in spans}
    branch_pairs = _branch_pairs(lines, base_exclusions)
    branch_targets = [t for t, _ in branch_pairs]
    fns, cur, name, prev, tab, last, hist, at = {}, None, None, "", None, [], [], 0
    for ln in dis.splitlines():
        m = FN.match(ln)
        if m:
            name = m.group(1)
            if name in fns:                      # (two static functions of one name: the second its own entry)
                name = f"{name}#{sum(1 for k in fns if k.split('#')[0] == name) + 1}"
            cur = {"addr": None, "frame": 0, "calls": set(), "indirect": False, "refs": set(), "var": False,
                   "defs": {}, "slots": {}}
            fns[name] = cur
            prev = ""
            continue
        m = INS.match(ln)
        if not m or cur is None:
            continue
        a, text = int(m.group(1), 16), m.group(3).strip()
        raw = bytes(int(x, 16) for x in m.group(2).split())
        if a < at:                               # (ours) a section at a lower address (.ram_text after .text)
            tab = None
        at = a
        if skip(a):                              # (the ELF's objects and word tables are data, not code)
            continue
        if tab is not None:                      # (a tbh / tbb table: data, not code, up to its nearest target)
            if a < tab["end"]:
                tab["bytes"] += raw
                w, bs = tab["unit"], tab["bytes"]
                while tab["k"] + w <= len(bs) and tab["start"] + tab["k"] < tab["end"]:
                    e = int.from_bytes(bs[tab["k"]:tab["k"] + w], "little")
                    if e:                        # (an entry: halfwords from the table to its target)
                        ne = min(tab["end"], tab["start"] + 2 * e)
                        if ne < tab["end"]:
                            tab["end"] = _cap_target(tab["start"], ne, branch_pairs, branch_targets)
                    tab["k"] += w
                if a + len(raw) > tab["end"]:
                    STRADDLE.append(f"{name} {a:x}")
                    tab = None
                continue
            tab = None
        if re.match(r"^tb[bh] \[r\d+\]", text):
            w = 2 if text.startswith("tbh") else 1
            n = next((int(x.group(1)) + 1 for t in reversed(last) for x in [re.match(r"^if \(r\d+ > (\d+)\)", t)] if x), None)
            if n is None:                        # (bounded by a mask instead of a test: the index register's last write)
                n = table_entries(cur, re.search(r"\[(r\d+)\]", text).group(1))
            st = a + len(raw)
            end0 = st + (n * w + 1) // 2 * 2 if n else st + 0x20000
            end0 = _cap_target(st, end0, branch_pairs, branch_targets)
            tab = {"start": st, "unit": w, "k": 0, "bytes": b"", "end": end0}
        last = (last + [text])[-5:]
        d = DEF.match(text)                      # (the index's mask: the last write to its register, read below)
        if d:
            cur["defs"][d.group(1)] = text if text.startswith(d.group(1) + " = ") else ""
        st = SLOT_ST.match(text)
        if st:                                   # (a store into the frame: the slots it touches forgotten, a word's kept)
            o, w = int(st.group(2) or 0), {"b": 1, "h": 2}.get(st.group(1), 4)
            cur["slots"] = {k: v for k, v in cur["slots"].items() if k + 4 <= o or k >= o + w}
            if w == 4:
                cur["slots"][o] = cur["defs"].get(st.group(3), "")
        elif SP_MOVE.search(text):               # (sp moved: every slot's offset is another)
            cur["slots"] = {}
        hist = (hist + [text])[-12:]
        if cur["addr"] is None:
            cur["addr"] = a
        f = frame_of(text)
        if f < 0:
            cur["var"] = True
        else:
            cur["frame"] += f
        c, g = CALL.match(text), GOTO.match(text)
        if c:
            cur["calls"].add((c.group(1), c.group(2) is None, int(c.group(3), 16)))
        elif g:
            if g.group(2) is None and g.group(1) != name.split("#")[0]:      # (a tail call: another function's first address)
                cur["calls"].add((g.group(1), True, int(g.group(3), 16)))
        elif CALLR.match(text):
            cur["indirect"] = "call"
        elif GOTOR.match(text) and WORD_LOAD.search(prev):
            _check_word_table(hist, prev, layout, table_end)
        elif GOTOR.match(text) and not TABLE.search(prev):
            cur["indirect"] = cur["indirect"] or "goto"      # (a jump table, or an indirect tail call)
        else:
            cur["refs"].update(int(ad, 16) for _, ad in REF.findall(text))
        prev = text
    return fns


class TableError(ValueError):
    """the stack check cannot bound the ELF's data tables: a missing or malformed layout, or a table's entries"""


def elf_layout(path):
    """the ELF32's executable sections, their bytes and their symbols: sections {name: (start, end)},
    bytes {name: (start, data)}, funcs/objects [(section, start, end, name)], tables [(section, start, name)]"""
    b = open(path, "rb").read()
    if len(b) < 52 or b[:4] != b"\x7fELF" or b[4:6] != b"\x01\x01":
        raise TableError(f"{path}: not a little-endian 32-bit ELF")
    shoff, = struct.unpack_from("<I", b, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", b, 0x2E)
    if shentsize < 40 or shstrndx >= shnum or shoff + shnum * shentsize > len(b):
        raise TableError(f"{path}: malformed section table")

    def shdr(i):
        return struct.unpack_from("<IIIIIIIIII", b, shoff + i * shentsize)

    def cstr(buf, o):
        end = buf.find(b"\0", o)
        if o >= len(buf) or end < 0:
            raise TableError(f"{path}: unterminated string")
        return buf[o:end].decode("utf-8", "replace")

    secs = [shdr(i) for i in range(shnum)]
    shstr = b[secs[shstrndx][4]:secs[shstrndx][4] + secs[shstrndx][5]]
    sections, sec_bytes, exec_idx = {}, {}, {}
    for i, sec in enumerate(secs):
        if i and (sec[2] & 0x6) == 0x6:          # (allocated and executable)
            name, addr, off, size = cstr(shstr, sec[0]), sec[3], sec[4], sec[5]
            if off + size > len(b):
                raise TableError(f"{path}: section {name} past the file")
            sections[name] = (addr, addr + size)
            sec_bytes[name] = (addr, b[off:off + size])
            exec_idx[i] = name
    sym_idx = next((i for i, sec in enumerate(secs) if i and sec[1] == 2), None)   # (SHT_SYMTAB)
    if sym_idx is None:
        raise TableError(f"{path}: no .symtab")
    sym = secs[sym_idx]
    if sym[6] >= shnum or secs[sym[6]][1] != 3:  # (its linked SHT_STRTAB)
        raise TableError(f"{path}: no .strtab")
    strsec = secs[sym[6]]
    if strsec[4] + strsec[5] > len(b) or sym[4] + sym[5] > len(b):
        raise TableError(f"{path}: table past the file")
    strtab = b[strsec[4]:strsec[4] + strsec[5]]
    entsize = sym[9] or 16
    if entsize < 16 or sym[5] % entsize:
        raise TableError(f"{path}: malformed .symtab")
    funcs, objects, tables = [], [], {}
    labels = set()
    for o in range(sym[4], sym[4] + sym[5], entsize):
        no, val, size, info, _, shndx = struct.unpack_from("<IIIBBH", b, o)
        if shndx not in exec_idx:
            continue
        sec, name = exec_idx[shndx], cstr(strtab, no)
        labels.add((sec, val))
        typ, bind = info & 0xF, info >> 4
        if typ == 2:
            funcs.append((sec, val, val + size, name))
        elif typ == 1:
            objects.append((sec, val, val + size, name))
        elif typ == 0 and bind == 0 and name.startswith(".Ljta"):
            key = (sec, val)
            if key not in tables or name < tables[key]:
                tables[key] = name
    return {"sections": sections, "bytes": sec_bytes, "funcs": sorted(funcs), "objects": sorted(objects),
            "tables": sorted((sec, val, name) for (sec, val), name in tables.items()),
            "labels": sorted(labels)}


def elf_words(path):
    """every 4-aligned little-endian word of the ELF's allocated sections (the tables of function pointers)"""
    b = open(path, "rb").read()
    if b[:4] != b"\x7fELF" or b[4] != 1:
        raise SystemExit(f"stack_depth: {path}: not a 32-bit ELF")
    shoff, = struct.unpack_from("<I", b, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", b, 0x2E)
    words = set()
    for i in range(shnum):
        _, typ, flags, _, off, size = struct.unpack_from("<IIIIII", b, shoff + i * shentsize)
        if not flags & 2 or typ == 8:            # (allocated, with contents: not NOBITS)
            continue
        for o in range(off, off + size - 3, 4):
            words.add(struct.unpack_from("<I", b, o)[0])
    return words


HW_ONLY = re.compile(r"^(isr_|fm1_fatal_stubs$|fm1_cpu1_entry$|_start$)")   # (reached by the hardware only)


def analyse(dis, words, irs=None, bounds=None, layout=None):
    """-> {main, irq, irq_total, taken, notes, depth}: dis the disassembly, words the ELF's, irs the optimised IR's
    texts (none: every indirect call reaches every function whose address the image holds), layout the ELF's data"""
    fns = parse(dis, layout)
    start = {v["addr"]: k for k, v in fns.items() if v["addr"] is not None}
    taken = set()
    for v in fns.values():
        taken |= {start[a] for a in v["refs"] if a in start}
    taken |= {start[w] for w in words if w in start}
    taken = {t for t in taken if not HW_ONLY.match(t)}
    irt, stats = stack_ir.targets(irs) if irs else ({}, {"calls": 0, "any": 0})
    memo, notes = {}, {"recursion": set(), "unknown": set(), "unresolved": set(), "var": set(),
                       "indirect, all taken": set(), "indirect, a jump table": set()}

    base = {}
    for k in fns:
        base.setdefault(k.split("#")[0], []).append(k)

    def targets(f):
        if f.split("#")[0] in irt:                # (the IR's names: each copy of a name its targets, every copy)
            return {x for g in irt[f.split("#")[0]] if not HW_ONLY.match(g) for x in base.get(g, [])}   # (ours:
            # the hardware's entries, assembly the IR only declares, are written to vectors, never called)
        if fns[f]["indirect"] == "goto" and irs:
            notes["indirect, a jump table"].add(f)   # (its IR calls nothing indirectly: a switch's table)
            return set()
        notes["indirect, all taken"].add(f)
        return set(taken)

    def callees(f):
        out = set()
        for name, whole, addr in fns[f]["calls"]:
            if addr in start:                    # (by address: a name may be two functions')
                out.add(start[addr])
            elif name in fns and whole:
                out.add(name)
            else:
                notes["unknown"].add(f"{f} -> {name}")
                if not name.startswith(".L"):    # (a local label is a branch within f; a named target counted as 0 is not)
                    notes["unresolved"].add(f"{f} -> {name}")
        if fns[f]["indirect"]:
            out |= targets(f)
        return out

    sys.setrecursionlimit(100000)

    bounds = {**BOUNDS, **(bounds or {})}

    def in_bounded_cycle(f, path):
        """(ours) an outlined piece met again on path: whether a function with a bound is on the way round since its last
        visit. Every way round then uses up a pass of one, so the walk ends, at the bounds' own cut"""
        since = path[len(path) - path[::-1].index(f):]
        return OUTLINED.match(f) and any(g.split("#")[0] in bounds and not OUTLINED.match(g) for g in since)

    def walk(f, path):
        """-> (bytes, path, cut, met): cut, the functions on the path above whose bound cut this one's tree short (the
        result holds only below that path, so it is not kept); met, every bounded function its tree counted passes of
        (a kept result is reused only where none of them is on the path)"""
        n = path.count(f)
        if n:
            b = bounds.get(f.split("#")[0])
            if b is None and not in_bounded_cycle(f, path):
                notes["recursion"].add(f)
                return 0, [f + " (recursion)"], {f}, {f}
            if b is not None and n >= b:
                return 0, [], {f}, {f}           # (a bounded cycle: unrolled to its bound, each pass its frames)
        elif f in memo and not memo[f][3] & set(path):
            return memo[f]
        if fns[f]["var"]:
            notes["var"].add(f)
        best, bpath, cut, met = 0, [], set(), set()
        p2 = path + (f,)
        for c in callees(f):
            d, p, ct, mt = walk(c, p2)
            cut |= ct
            met |= mt
            if d > best:
                best, bpath = d, p
        if f.split("#")[0] in bounds:
            met.add(f)
        if not n:
            cut.discard(f)                       # (cuts against this call of it: its own tree's)
        r = (fns[f]["frame"] + best, [f] + bpath, frozenset(cut), frozenset(met))
        if not n and not cut and not any(x.endswith("(recursion)") for x in bpath):
            memo[f] = r
        return r

    def depth(f, onpath=()):
        d, p, _, _ = walk(f, tuple(onpath))
        return d, p

    out = {"main": None, "irq": [], "taken": len(taken), "ir_calls": stats}
    roots = [r for r in MAIN_ROOTS if r in fns]
    out["main"] = max((depth(r) for r in roots), default=(0, []))
    tot = 0
    for lvl, stubs in ISR_LEVELS:
        d = max((depth(s) for s in stubs if s in fns), default=(0, []))
        out["irq"].append((lvl, d[0], d[1]))
        tot += d[0]
    out["irq_total"] = tot
    cyc = {}
    for f in notes["recursion"]:                 # (each recursion's shortest cycle, for the report)
        prev, todo = {f: None}, [f]
        while todo and f not in cyc:
            nxt = []
            for g in todo:
                for c in callees(g):
                    if c == f:
                        p, x = [f], g
                        while x is not None:
                            p.append(x)
                            x = prev[x]
                        cyc[f] = list(reversed(p))
                        break
                    if c not in prev:
                        prev[c] = g
                        nxt.append(c)
                if f in cyc:
                    break
            todo = nxt
    out["cycles"] = cyc
    out["notes"] = {k: sorted(v) for k, v in notes.items()}
    out["frames"] = {k: v["frame"] for k, v in fns.items()}
    out["depth"] = depth
    out["callees"] = callees                     # (ours) for another root's own check (RESON-8 tools/c1_stack.py, CPU1):
    out["live"] = notes                          # what a function calls, and the notes its walk adds to
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dis")
    ap.add_argument("elf")
    ap.add_argument("--ir", action="append", default=[], help="a unit's LLVM IR (the indirect calls by signature)")
    ap.add_argument("--bound", action="append", default=[], help="FUNC=N: an app's recursion, N levels at most")
    ap.add_argument("--json")
    ap.add_argument("--fn", action="append", default=[], help="also print this function's depth and path")
    a = ap.parse_args(argv)
    r = analyse(open(a.dis, errors="replace").read(), elf_words(a.elf),
                [open(p, errors="replace").read() for p in a.ir], {k: int(v) for k, v in (x.split("=") for x in a.bound)},
                elf_layout(a.elf))
    d, p = r["main"]
    print(f"main stack: {d:,} B  {' > '.join(p)}")
    for lvl, n, path in r["irq"]:
        print(f"  ssp {lvl:30s} {n:6,} B  {' > '.join(path)}")
    print(f"interrupt stack, nested: {r['irq_total']:,} B")
    print(f"address-taken functions (an indirect call's targets): {r['taken']}")
    st = r["ir_calls"]
    if st["calls"]:
        print(f"indirect calls in the IR: {st['calls']}, to any taken function (not followed): {st['any']} "
              f"{', '.join(sorted(set(st['any_in'])))}")
    if STRADDLE:
        print(f"tables' ends inside an instruction ({len(STRADDLE)}): {', '.join(STRADDLE[:20])}")
    for k, v in r["notes"].items():
        if v:
            print(f"{k}: {len(v)}: {', '.join(v[:40])}")
    for f, c in sorted(r["cycles"].items()):
        print(f"  cycle: {' > '.join(c)}")
    for f in a.fn:
        d, p = r["depth"](f)
        print(f"{f}: {d:,} B  {' > '.join(p)}")
    if a.json:
        with open(a.json, "w") as fh:
            json.dump({k: v for k, v in r.items() if k not in ("depth", "frames")}, fh, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
