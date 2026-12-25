#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""What may live in the cache RAM (app.h CR_*: data-cache ways used as RAM, fm1.toml cache_ram_ways), checked on every
build that puts something there, from the build's optimised IR, ELF and disassembly (build/app/*.opt.ll, reson8.elf,
reson8.dis). A USB controller's DMA into it crashed an FM-1 (fm1-base bc50247), the flash driver refuses it as a source or
a destination (FL_RAM_OK), and the second core's access has not been measured here, so a mistake is a crash or silent
corruption on the FM-1 that no host test shows. Nor an audio buffer, which this does not check: one there came out with
tones, the cause not found (fm1-base's device/audio_commit.c). For each object in section .cache_ram:

  the second core   no function CPU1 can reach (tools/c1_stack.py's reach: every job, the far calls and the tables'
                    calls included) names the object or gets a pointer into it: as an argument, from a global, a struct's
                    field, a return. Then the same by address: no constant in .cache_ram's range in its disassembly
  integers, asm     its address made an integer (how a DMA register or FL_RAM_OK takes one), given to inline assembly, or
                    passed to code with no body here: only in WAIVE, with why
  initial values    none: .cache_ram is NOLOAD, zeroed by its test at the start (fm1_cache_ram.h), and .data's image is
                    not copied there

    tools/cache_ram_reach.py [build/app/reson8.dis] [--objects a,b,...]
        --objects: these globals as if they were placed there (to ask about a candidate on any build); without it a build
        with nothing in .cache_ram passes at once

A pointer is followed through GEPs, phis, selects, integer sums, arguments, returns and memory (a global, a struct's
field by its TBAA path); one stored where that cannot be told is taken to be readable by every load that cannot be told
either. Not seen: an index past an object's end, a pointer copied inside a struct by memcpy to one of another type."""
import argparse
import bisect
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "base/tools"), str(ROOT / "tools")]
import stack_depth  # noqa: E402
import stack_ir  # noqa: E402
from stack_ir import ASSIGN, CALL_ATTR, DEF, FREF, split_top, take_type  # noqa: E402

CACHE = (0x01F28000, 0x01F2F000)
C1_ROOT = "fm1_cpu1_main"
# {(function, object): why its address as an integer (or in assembly) is safe there}
WAIVE: dict[tuple[str, str], str] = {}

NODE = re.compile(r'^!(\d+) = !\{!"([^"]*)"((?:, !\d+, i64 \d+)*)')
TAGN = re.compile(r"^!(\d+) = !\{!(\d+), !(\d+), i64 (\d+)")
SECT = re.compile(r'^@"?([\w.$]+)"? = .*?(?:global|constant) (.*), section "\.cache_ram[^"]*"')
IMM = re.compile(r"^\s*([0-9a-f]+):.*?\b(3[12]\d{6})\b", re.M)
CALL = re.compile(r'\b(?:call|invoke) (.*)$')
FLOWS = ("add", "sub", "and", "or", "ptrtoint", "inttoptr", "bitcast", "freeze", "insertelement", "extractelement",
         "insertvalue", "extractvalue", "shufflevector", "phi", "select")


class Fn:
    def __init__(self, name, sig, params):
        self.name, self.sig, self.params, self.lines = name, sig, params, []


def parse(texts):
    """-> functions {(unit, name): Fn}, tags {unit: {tag: (struct, offset, access)}},
    the struct "" for a scalar's, placed {object: initialiser is zero},
    inits {global: names its initialiser holds}, const {(unit, global): the function a global no code writes holds}"""
    fns, tags, placed, inits, const = {}, {}, {}, {}, {}
    for u, text in enumerate(texts):
        nodes, raw, cur = {}, {}, None
        for ln in text.splitlines():
            if cur is not None:
                if ln.startswith("}"):
                    cur = None
                elif ln.strip():
                    cur.lines.append(ln.strip())
                continue
            m = DEF.match(ln)
            if m:
                params = [x.split()[-1] for x in split_top(m.group(3)) if x and x != "..."]
                cur = fns[(u, m.group(2))] = Fn(m.group(2), stack_ir.ir_types(m.group(3)), params)
                continue
            m = NODE.match(ln)
            if m:
                nodes[m.group(1)] = (m.group(2), [(a, int(b)) for a, b in re.findall(r"!(\d+), i64 (\d+)", m.group(3))])
            m = TAGN.match(ln)
            if m:
                raw[m.group(1)] = (m.group(2), m.group(3), int(m.group(4)))
            m = SECT.match(ln)
            if m:
                placed[m.group(1)] = bool(re.search(r"\b(zeroinitializer|undef)\b", m.group(2))) or \
                    bool(re.search(r"^\S+ (0|null)$", m.group(2)))
            m = stack_ir.GLOBAL.match(ln)
            if m and not ln.startswith("@llvm."):
                inits.setdefault(m.group(1), set()).update(FREF.findall(m.group(2)))
                one = re.match(r'internal (?:unnamed_addr )?(?:global|constant) ptr @"?([\w.$]+)"?(?:,|$)', m.group(2))
                if one and len(re.findall(rf"@{re.escape(m.group(1))}\b(?!\.)", text)) == \
                        len(re.findall(rf"= load (?:volatile )?ptr, ptr @{re.escape(m.group(1))}\b(?!\.)", text)) + 1:
                    const[u, m.group(1)] = one.group(1)   # (named by loads alone, but for its own line)
        tags[u], shape = {}, {}
        t = tags[u]

        def struct(n, depth=0):                      # (a struct's name; one with none by its members, so two of them
            name, fields = nodes.get(n, ("?", []))   # are one key only when they look the same)
            if name or depth > 6:
                return name or "..."
            if n not in shape:
                shape[n] = "{" + ",".join(f"{struct(m, depth + 1)}@{o}" for m, o in fields) + "}"
            return shape[n]
        for k, (b, a, off) in raw.items():
            acc = nodes.get(a, ("?", []))[0]
            if b == a or b not in nodes:             # (a scalar access: no struct)
                t[k] = ("", 0, acc)
                continue
            while True:                              # (the innermost struct at that offset: an outer and an inner path
                fields = [(n, o) for n, o in nodes[b][1] if o <= off]    # to one field are one key)
                if not fields or not nodes.get(fields[-1][0], ("", []))[1] or fields[-1][0] == a or \
                        len(nodes[fields[-1][0]][1]) == 1 and nodes[fields[-1][0]][1][0][1] == 0 and \
                        not nodes[nodes[fields[-1][0]][1][0][0]][1]:
                    break
                b, off = fields[-1][0], off - fields[-1][1]
            t[k] = (struct(b), off, acc)
    return fns, tags, placed, inits, const


class Flow:
    def __init__(self, fns, tags, inits, const, irt, objs):
        self.fns, self.tags, self.irt, self.objs = fns, tags, irt, objs
        self.const = const                           # {(unit, global): the one function it always holds}
        self.defs = {k: {p: ("param", i) for i, p in enumerate(f.params)} for k, f in fns.items()}
        for k, f in fns.items():
            for ln in f.lines:
                a = ASSIGN.match(ln)
                if a:
                    self.defs[k][a.group(1)] = ("ins", a.group(2))
        self.byname = {}
        for k in fns:
            self.byname.setdefault(k[1], []).append(k)
        self.mem = {("G", g): v & objs for g, v in inits.items() if v & objs and g not in objs}   # key -> objects
        self.leaked = {("G", n) for v in inits.values() for n in v}   # places whose own address is in memory

    def callees(self, k, ln):
        """the bodies a call reaches, its arguments, its callee's name (None: through a pointer)"""
        c = CALL_ATTR.sub("", CALL.search(ln).group(1))
        if re.search(r"\basm\b", c.split("(")[0] + c[:60]):
            return [], [c], "asm"
        m = re.search(r'(@"?[\w.$]+"?|%[\w.$]+)\((.*)\)', c)
        if not m:
            return [], [c], "asm"
        args, name = split_top(m.group(2)), m.group(1).strip('@"')
        if m.group(1)[0] == "%":
            ty = tuple(take_type(x)[0] for x in args)
            far = re.search(r"^load (?:volatile )?ptr, ptr @\"?([\w.$]+)", str(self.defs[k].get(m.group(1), ("", ""))[1]))
            if far and (k[0], far.group(1)) in self.const:   # (a far call: its global holds one function)
                g = self.const[k[0], far.group(1)]
                return [(k[0], g)] if (k[0], g) in self.fns else self.byname.get(g, []), args, g
            return [x for g in self.irt.get(k[1], ()) for x in self.byname.get(g, ())
                    if len(self.fns[x].sig) == len(ty) and self.fns[x].sig == ty], args, None
        same = [(k[0], name)] if (k[0], name) in self.fns else self.byname.get(name, [])
        return same, args, name

    def reach(self, root):
        tree, todo = set(self.byname.get(root, ())), list(self.byname.get(root, ()))
        while todo:
            k = todo.pop()
            for ln in self.fns[k].lines:
                if CALL.search(ln):
                    for c in self.callees(k, ln)[0]:
                        if c not in tree:
                            tree.add(c)
                            todo.append(c)
        return tree

    def of(self, v, val):
        """the objects a value (or an instruction's operands) may point into"""
        out = set()
        for n in FREF.findall(v):
            if n in self.objs:
                out.add(n)
        for n in re.findall(r"%[\w.$]+", v):
            out |= val.get(n, set())
        return out

    def keys(self, k, addr, ln, defs, point):
        """the memory an access is to -> (its struct's field or None, its places, its type): a place a global, a
        local, or ("ESC",), one not told. Pointers of one type may alias there, of two do not (the compiler's own rule,
        -fstrict-aliasing)"""
        m = re.search(r"!tbaa !(\d+)", ln)
        t = self.tags[k[0]].get(m.group(1)) if m else None
        return (("S", t[0], t[1]) if t and t[0] else None), self.places(k, addr, defs, point), t[2] if t else "?"

    def length(self, k, v):
        """an address as an integer that only makes a length or an alignment: every use a difference with another one,
        a comparison, or its low bits"""
        for ln in self.fns[k].lines:
            if re.search(rf"{re.escape(v)}(?![\w.$])", ln) and not re.match(rf"{re.escape(v)} = ", ln) and not re.match(
                    r"%[\w.$]+ = (icmp |(sub|xor) (nuw |nsw )*i32 (%[\w.$]+|ptrtoint \(.*\)), (%[\w.$]+|ptrtoint \(.*\))|"
                    r"and i32 %[\w.$]+, ([0-9]|[12][0-9]|3[01])$)", ln):
                return False
        return True

    def leak(self, k, v, defs, point):
        self.leaked |= self.places(k, v.strip(), defs, point) - {("ESC",)}

    def places(self, k, addr, defs, point, seen=None):
        """the memory address addr is in, through GEPs, phis, selects, parameters and what a call returns"""
        seen = set() if seen is None else seen
        v = addr.strip()
        if v in seen:
            return set()
        seen.add(v)
        m = re.match(r'(?:getelementptr [^(]*\((?:[^,]+), ptr )?@"?([\w.$]+)"?', v)
        if m:
            return {("G", m.group(1))}
        if v in ("null", "undef", "poison"):
            return set()
        d = defs.get(v)
        if d and d[0] == "param":
            return point.get((k, d[1])) or {("ESC",)}
        ins, out = d[1] if d else "", set()
        if ins.startswith("alloca "):
            return {("L", k, v)}
        if ins.startswith("getelementptr"):
            return self.places(k, take_type(split_top(stack_ir.GEP.sub("", ins))[1])[1], defs, point, seen)
        if ins.startswith("phi "):
            for x in re.findall(r"\[\s*(.+?), %[\w.$]+ \]", ins):
                out |= self.places(k, x, defs, point, seen)
            return out
        if ins.startswith("select "):
            for x in split_top(re.sub(r"^select ", "", ins))[1:3]:
                out |= self.places(k, take_type(x)[1], defs, point, seen)
            return out
        if re.match(r"(tail |musttail |notail )?call ", ins):
            bodies = self.callees(k, ins)[0]
            if bodies:
                return set().union(*(point.get((c, "ret"), {("ESC",)}) for c in bodies))
        return {("ESC",)}

    def run(self, only=None):
        """the flow to its fixed point, over the functions of only (a call's arguments from only's callers alone, the
        memory as found so far), or over all of them: -> found"""
        scope = self.fns if only is None else {k: self.fns[k] for k in only}
        params, rets = {k: {} for k in scope}, {k: set() for k in scope}
        vals = {k: {} for k in scope}
        found, changed, point = {}, True, {}         # (point: a parameter -> the memory its callers' argument is)

        def grow(d, key, more):
            nonlocal changed
            if more - d.setdefault(key, set()):
                d[key] |= more
                changed = True

        while changed:
            changed = False
            for k, f in scope.items():
                val = vals[k]
                for p, s in params[k].items():
                    grow(val, p, s)
                for ln in f.lines:
                    self.step(k, ln, val, self.defs[k], grow, params, rets, found, scope, point)
        return found

    def step(self, k, ln, val, defs, grow, params, rets, found, scope, point):
        a = ASSIGN.match(ln)
        dst, ins = (a.group(1), a.group(2)) if a else (None, ln)
        ins = re.sub(r", ![a-z].*$", "", ins) if "call " not in ins else ins
        op = re.sub(r"^(tail|musttail|notail) ", "", ins).split(" ", 1)[0]

        def hit(kind, objs):
            for o in objs:
                found.setdefault((kind, k[1], o), ln[:200])
        for c in re.findall(r"ptrtoint \((.*?) to i32\)", ins) if op not in ("sub", "icmp") else ():
            hit("integer", self.objs & set(FREF.findall(c)))
        if op in ("call", "invoke"):
            if "@llvm.lifetime" in ins or "@llvm.assume" in ins:
                return
            bodies, args, name = self.callees(k, ins)
            for i, x in enumerate(args):
                if take_type(x)[0] == "ptr":
                    v = stack_ir.ARG_ATTRS.sub("", take_type(x)[1].strip())
                    v = re.sub(r"^(?:[a-z_]+(?:\(\d+\))? )*?(?:align \d+ )?(?=[%@]|getelementptr|null|inttoptr)", "", v)
                    for c in bodies:
                        if c in scope:
                            grow(point, (c, i), self.places(k, v, defs, point))
                s = self.of(x, val)
                if not s:
                    continue
                hit("use", s)
                if name == "asm":
                    hit("asm", s)
                elif name and name.startswith("llvm."):
                    if not name.startswith(("llvm.mem", "llvm.umin", "llvm.umax", "llvm.smin", "llvm.smax")):
                        hit("no body", s)
                elif not bodies:
                    hit("no body", s)
                for c in bodies:
                    if c in scope and i < len(self.fns[c].params) and take_type(x)[0] == "ptr":
                        grow(params[c], self.fns[c].params[i], s)
            if dst:
                got = set()
                for c in bodies:
                    got |= rets.get(c, set())
                if name and name.startswith(("llvm.umin", "llvm.umax", "llvm.smin", "llvm.smax")):
                    got |= self.of(ins, val)
                grow(val, dst, got)
        elif op == "store":
            v, addr = split_top(re.sub(r"^store (volatile |atomic )*", "", ins))[:2]
            if v.startswith("ptr "):
                self.leak(k, take_type(v)[1], defs, point)
            hit("use", self.of(addr, val))
            s = self.of(v, val)
            if s and v.startswith(("ptr", "<", "{", "[")):   # (an integer made of one: its ptrtoint is reported)
                hit("use", s)
                aptr = take_type(addr)[1].strip()
                if aptr.startswith("inttoptr"):
                    hit("integer", s)                # (a register)
                field, at, acc = self.keys(k, aptr, ln, defs, point)
                if field:
                    grow(self.mem, field, s)
                for x in at - {("ESC",)}:
                    grow(self.mem, x if not field else ("in",) + x, s)   # (a field's store there: not another field's)
                if ("ESC",) in at:
                    grow(self.mem, ("U" if field else "ESC", acc), s)
                    if not field:
                        hit("untold", s)
                if ("ESC",) in at or at & self.leaked:   # (what a load through a pointer not told may read)
                    grow(self.mem, ("T", acc), s)
        elif op == "load":
            ty, addr = split_top(re.sub(r"^load (volatile |atomic )*", "", ins))[:2]
            hit("use", self.of(addr, val))
            if ty.strip() == "ptr" or "x ptr" in ty:
                field, at, acc = self.keys(k, take_type(addr)[1].strip(), ln, defs, point)
                wide = acc in ("?", "any pointer")
                kinds = ["ESC"] + ([] if field else ["U"]) + (["T"] if not field and ("ESC",) in at else [])
                got = set(self.mem.get(field, ()))
                for key, s in list(self.mem.items()):
                    if key in at or not field and key[0] == "in" and key[1:] in at or key[0] in kinds and (wide or key[1] in (acc, "?", "any pointer")):
                        got |= s
                grow(val, dst, got)
        elif op == "ret":
            if ins.startswith("ret ptr"):
                grow(point, (k, "ret"), self.places(k, take_type(ins[4:])[1], defs, point))
                grow(rets, k, self.of(ins, val))
        elif op == "getelementptr" and dst:          # (the base, not the indices)
            grow(val, dst, self.of(split_top(stack_ir.GEP.sub("", ins))[1], val))
        elif op in FLOWS and dst:
            s = self.of(ins, val)
            if op == "sub" and s and len([x for x in split_top(ins) if self.of(x, val)]) > 1:
                s = set()                            # (two pointers' difference: a length)
            if s and op == "ptrtoint" and not self.length(k, dst):
                hit("integer", s)
            grow(val, dst, s)
        elif op in ("cmpxchg", "atomicrmw"):
            hit("use", self.of(ins, val))


def check(texts, dis=None, objects=None):
    """-> (objects, problems, notes)"""
    fns, tags, placed, inits, const = parse(texts)
    objs = set(objects) if objects is not None else set(placed)
    if not objs:
        return objs, [], []
    unknown = objs - set(inits)
    problems = [f"{o}: no such global in the IR" for o in sorted(unknown)]
    problems += [f"{o}: has an initial value, and .cache_ram is only zeroed (NOLOAD)" for o, z in sorted(placed.items())
                 if o in objs and not z]
    irt, _ = stack_ir.targets(texts)
    fl = Flow(fns, tags, inits, const, irt, objs)
    if C1_ROOT not in fl.byname:
        return objs, problems + [f"no {C1_ROOT} in the IR"], []
    c1 = fl.reach(C1_ROOT)
    whole = fl.run()
    c1_found = fl.run(c1)
    seen, notes = set(), [f"{len(c1)} functions on the second core"]
    for (kind, f, o), ln in sorted(c1_found.items()):
        if (f, o) not in seen:
            seen.add((f, o))
            problems.append(f"{o}: the second core's {f} reaches it: {ln}")
    for (kind, f, o), ln in sorted(whole.items()):
        if kind in ("integer", "asm", "no body"):
            if (f, o) in WAIVE:
                notes.append(f"{o} in {f} ({kind}): {WAIVE[f, o]}")
            else:
                problems.append(f"{o}: {kind} in {f}: {ln} (WAIVE, with why, if it is safe)")
        elif kind == "untold":
            notes.append(f"{o}: a pointer to it stored untold in {f}: {ln}")
    if dis is not None:
        problems += in_dis(dis, texts, {n for _, n in c1})
    return objs, problems, notes


def in_dis(dis, texts, names):
    """the disassembly's own word: CPU1's functions there are the IR's, and none holds an address of the cache RAM"""
    out, layout = [], stack_depth.elf_layout(dis.with_suffix(".elf"))
    text = dis.read_text(errors="replace")
    r = stack_depth.analyse(text, stack_depth.elf_words(dis.with_suffix(".elf")), texts, bounds(), layout)
    tree, todo = {C1_ROOT}, [C1_ROOT]
    while todo:
        for c in r["callees"](todo.pop()):
            if c not in tree:
                tree.add(c)
                todo.append(c)
    bad = sorted(f for f in tree if f.split("#")[0] not in names and not f.startswith("OUTLINED"))
    if bad:
        out.append(f"on the second core in the disassembly, not in the IR's reach: {' '.join(bad[:12])}")
    starts = sorted((v["addr"], f) for f, v in stack_depth.parse(text, layout).items() if v["addr"] is not None)
    at, seen = [a for a, _ in starts], set()
    for m in IMM.finditer(text):
        v = int(m.group(2))
        if CACHE[0] - 0x100 <= v < CACHE[1]:         # (a little below: an index counted from under an object's start)
            i = bisect.bisect_right(at, int(m.group(1), 16)) - 1
            f = starts[i][1] if i >= 0 else "?"
            if f in tree and (f, v) not in seen:
                seen.add((f, v))
                out.append(f"the second core's {f} holds the cache RAM's address {v:#x}")
    return out


def bounds():
    import tomllib
    conf = tomllib.loads((ROOT / "app/fm1.toml").read_text())
    return {k: int(v) for k, v in (b.split("=") for b in conf.get("stack_bounds", []))}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dis", nargs="?", default="build/app/reson8.dis")
    ap.add_argument("--objects")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    dis = Path(a.dis)
    texts = [p.read_text(errors="replace") for p in sorted(dis.parent.rglob("*.opt.ll"))]   # (as tools/c1_stack.py)
    if not texts:
        sys.exit(f"cache_ram_reach: no optimised IR in {dis.parent} (*.opt.ll: fm1.toml stack_check)")
    objs, problems, notes = check(texts, dis, a.objects.split(",") if a.objects else None)
    if not objs:
        print("  ok    the cache RAM: nothing placed there (.cache_ram empty)")
        return
    print(f"  {'FAIL ' if problems else 'ok   '} the cache RAM: {', '.join(sorted(objs))}: "
          + ("see below" if problems else "the second core reaches none, no address made an integer"))
    for p in problems:
        print(f"        {p}")
    if a.v:
        for n in notes:
            print(f"        note: {n}")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
