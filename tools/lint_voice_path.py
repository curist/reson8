#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The voice path and the sink stage own by parameter (voice-path ownership spec, own 6).

Why: a stretch's render runs on both cores at once, a track's voices split between them. A render may write only what
its voice or its core owns, and that reaches it through its parameters, built outside it. A mutable global named in
the closure is a race no host test sees (the host renders one core after the other) and no compiler refuses. Which
memory a write lands in is the host audit's (own 7: dirty pages, ownership from the call's identity); this lint holds
the four rules that do not depend on how the code is spelt.

The closures: VOICE_ROOTS (voice_render, tail_render) and SINK_ROOTS (bus_post, kit_ring, kit_slots: the inner functions
of synth.h's public sink wrappers synth_bus_out, synth_kit_ring and synth_kit_slots, which bind the track's and the core's
storage and stay outside; bus_out_any, tap_bus and scope_take by the walk), each followed through every call over
app/dsp/**/*.{c,h} and base/include/fastmath.h. Rules 1-3 run in two views (tools/csrc.py): the device's defines (DEVICE_DEFINES) and the
same with XY_VPROF 1, the probe build.

1. No mutable object named. A closure's text -- every function-like and object-like macro it uses expanded there, so
   a macro's expansion is the expanding function's text -- names no non-const object at file or function scope: read,
   write, address or call (a function pointer). `const` tables are fine. The exceptions are REASONED, (name, the
   functions whose text names it, why, the task that removes it or None): a listed name in a function its entry does
   not list fails, and an entry a function it lists no longer names, in either view, fails as stale -- so the task that
   moves a global deletes its entry; an entry REASONED_CLOSURE names excuses one closure alone (none left: fq_flag's
   was the sink's alone until Task 8f). Also failing: a dereferenced literal address and inline assembly (an object no
   name holds).
2. The plan is const and the voice path sees no synth. In the voice path every synth_plan_t / trk_plan_t is const, no
   synth_t, struct synth, trk_sink_t or trk_ctl_t appears, and the plan (a name of a plan type, or a member of it)
   handed to a non-const pointer parameter fails (only a warning without -Werror). Every pointer member of
   synth_plan_t and trk_plan_t points to const. A sink root that is not one of SINK_WRAPPERS (synth.h's public
   entries) -- the inner functions, every one since Task 8f -- starts a closure that names no synth_t either.
   PLAN_REASONED lists a function a census keeps in today's form (empty: Task 8f split all three, own 5).
3. No cast drops const: a cast to a non-const pointer of something declared const or pointing to const, through
   void * included ((float *)(void *)pl->goff, a const void * local cast back).
4. Host-only state is marked. app/dsp in three host views -- PLAT_HOST 1 with AUDIT_ON 1, with SYNTH_QUICK_CHECK 1,
   with SYNTH_COUNT 1 -- is diffed with the device view, file- and function-scope definitions: a non-const object one
   of them defines and the device view does not carries HOST_INSTR (the audit's one exclusion, audit.h; the marker is
   the macro, or its bare `__attribute((section("__HOST_INSTR,...` spelling: the host's unity build defines
   `__attribute__` away, so that spelling never marks); one the device view defines carries none (a `#ifdef PLAT_HOST
   ... #else ...` pair is no host-only object, and marking it would hide device storage from the audit). HOST_DATA
   lists host-only render data that stays in the checked range, unmarked, each with its reason.

The machinery: calls are resolved by scope (the caller's file and the headers it includes, transitively, plus the
external functions of the set's .c files); two visible definitions of a callee or a macro fail; a callee with no body
fails unless EXTERNAL lists it; a call through a pointer is followed only where POINTER_CALLS lists it, a member call
only on a receiver declared a pointer to the listed type (the h1 instruments' render/seed/block/note, their targets
read from each h1_inst_t initialiser), a typed entry never through a bare name. A call's callee is the whole
postfix expression before its `(`: a name, a member chain, a parenthesised group wherever it stands (after else,
do, return or an if's head), its indexes and argument lists, through any mix of parentheses, casts, * and & ((*p),
((in)->m), (*(in->m)), (*&p), ((T (*)(...))p), (v->tbl)[0], f(a)(b)). Stripped of its parentheses, casts, * and &, a
name or a member is checked as the plain call; anything else (an index, a call's result, a conditional, a comma)
fails as a pointer call POINTER_CALLS cannot list. The sink
does not follow efx_slot_* (a slot's own: it writes the shared efx_pool by design, own 1). Braces the view leaves
unbalanced fail. A finding's line may carry `lint_vp: <reason>`; a waiver with no reason fails. Each finding is
file:line: function: rule N: what. Exit 1 with them.

What the audit covers instead (own 6-7): which memory a write lands in. Another voice's state or row, another core's
flag, counters or pair, another track's sink or slot run, the plan, a stray global, the voice writing k: each by the
memory it touches, whatever the spelling (v - 2 handed on, a pointer walked into the next row, an alias moved, a
pointer member bound into a local). It cannot see writes of the same value, reads, device-only branches, the
device's sizes, or a write to the heap or a stack: it protects the image's __data, __bss and __common alone, so a write
through a pointer member into a malloc'd buffer or another call's frame passes both it and this lint.

What this lint cannot see:
- a read or write through a parameter's pointer members (v->dl[0], k->l[j]): no mutable name appears -- the audit's;
- the index or the identity: a REASONED name at another voice's or core's index ([vi ^ 1], [1 - c]) in a function
  its entry lists passes -- the audit's;
- device-only branches no fixture plants: an arm the device view keeps names its globals here, but the audit never
  runs it and no fixture writes through it;
- a block-scope name shadowing a global in one block hides the global in the whole function (no block scopes);
- a function whose body is outside the set (engine.c, the scheduler) is in no closure: a call into it fails as
  bodiless.

    tools/lint_voice_path.py [--root DIR]      (make lint)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from csrc import DEVICE_DEFINES, KEYWORDS, blank, calls, functions, line_of, split_top  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
FILES = ("app/dsp/**/*.c", "app/dsp/**/*.h", "base/include/fastmath.h")
HOST_FILES = ("app/dsp/**/*.c", "app/dsp/**/*.h")
INCLUDE_DIRS = ("app/dsp", "app/dsp/h1", "base/include")
VOICE_ROOTS = ("voice_render", "tail_render")
# a header that is a piece of one .c file (included in its middle, its statics' names used freely): it sees what that file does
PIECE_OF = {"app/dsp/tail.h": "app/dsp/synth.c", "app/dsp/pulse_tail.h": "app/dsp/synth.c"}
SINK_ROOTS = ("bus_post", "kit_ring", "kit_slots")
# synth.h's public sink entries: they take the synth_t (own 5's thin wrappers, outside the closure: each binds its
# track's and its core's storage, sink_bind, and calls its inner function). A sink root none of these names (an inner
# function: every SINK_ROOTS entry) starts a closure rule 2 holds to no synth_t
SINK_WRAPPERS = ("synth_bus_out", "synth_kit_ring", "synth_kit_slots")
VIEWS = (("", DEVICE_DEFINES), ("XY_VPROF 1", {**DEVICE_DEFINES, "XY_VPROF": 1}))
HOST_VIEWS = (("PLAT_HOST 1, AUDIT_ON 1", {**DEVICE_DEFINES, "PLAT_HOST": 1, "AUDIT_ON": 1}),
              ("PLAT_HOST 1, SYNTH_QUICK_CHECK 1", {**DEVICE_DEFINES, "PLAT_HOST": 1, "SYNTH_QUICK_CHECK": 1}),
              ("PLAT_HOST 1, SYNTH_COUNT 1", {**DEVICE_DEFINES, "PLAT_HOST": 1, "SYNTH_COUNT": 1}))

# rule 1's exceptions: (name, the functions whose text names it, why, the task that removes it or None)
REASONED = (
    ("pip_wt", ("pip_render",), "init-once: synth_init fills it before the first render; const would put it in XIP "
                                "flash, a flash read a sample (own 2)", None),
    ("hyb_np", ("hyb_rate",), "init-once: synth_init fills it before the first render (own 2)", None),
)
UNTIL = (None, "8c", "8d", "8e", "8f")
# a REASONED name whose entry excuses one closure alone: name -> "voice" or "sink" (none since Task 8f: fq_flag's, the
# sink's alone in 8d, went when the sink reached its core's flag through its context, fq_rng_end_at)
REASONED_CLOSURE = {}
# rule 2's exceptions: (function, why, until) -- a sink function a census keeps in today's form (own 5); none: Task 8f
# split all three
PLAN_REASONED = ()
# rule 4's exceptions: host-only render data, unmarked, in the audit's checked range: (name, why)
_SR = "synth_render's sinks k (host-only render data: synth_test, dsp_hash, efx_test, the benches and the tools' " \
      "renderers post into them), in the audit's checked range: its voice_writes_k plant writes it (own 6)"
HOST_DATA = (
    ("sr_l", _SR), ("sr_r", _SR), ("sr_s1", _SR), ("sr_s2", _SR),
    ("mx_dummy", "fx.c's master with no slot bound: an empty slot that carries the hook (host-only render data the "
                 "master mix's bracket writes), in the audit's checked range (owner-side ruling, Task 8a)"),
)

# Calls with no body in the file set: (name, why)
EXTERNAL = {
    "fm1_ftoi_even": "the FPU's round-to-even conversion (base/bsp/chip/fm1_fpu.h, inline asm): a value",
    "fm1_cx_exp": "the math coprocessor's e^x (base/bsp/chip/fm1_fpu.h, inline asm): a value",
    "fm1_cx_ln": "the math coprocessor's ln x (base/bsp/chip/fm1_fpu.h, inline asm): a value",
    "fm1_cx_own": "its argument, in a register of its own (base/bsp/chip/fm1_fpu.h, an empty inline asm): a value",
    "fm1_cx_sincospi": "the math coprocessor's sin and cos of pi x (base/bsp/chip/fm1_fpu.h, inline asm): its two "
                       "out-parameters, the caller's own locals or the qm_ helper's",
    "fm1_in_order": "a hold on the compiler's order (base/bsp/chip/fm1_fpu.h, an empty inline asm): its three arguments are "
                    "the caller's own locals, their values as they were",
    "plat_cycles": "the platform's cycle counter (engine.c sets synth_clock to it): a read",
}
EXTERNAL_PREFIX = ("__builtin_",)
# Calls through a pointer: member or variable name -> (how the targets are found, its argument, the receiver's type)
#   ("h1", field, type): each h1_inst_t initialiser's value at the field's position, on a receiver of that type
#   ("ext", target, type): the target has no body in the set (type: on a receiver of that type only, else None)
POINTER_CALLS = {
    "render": ("h1", "render", "h1_inst_t"), "seed": ("h1", "seed", "h1_inst_t"),
    "block": ("h1", "block", "h1_inst_t"), "note": ("h1", "note", "h1_inst_t"),
    "clk": ("ext", "plat_cycles", "core_own_t"),
}
H1_STRUCT = ("app/dsp/h1/h1_inst.h", "h1_inst_t")
SINK_NOT_FOLLOWED = re.compile(r"^efx_slot_")

WAIVER = re.compile(r"lint_vp:(?P<why>[^\n]*?)\s*(?:\*/|$)")
PLAN_TYPES = ("synth_plan_t", "trk_plan_t")
BANNED_VOICE = re.compile(r"\b(?:synth_t|trk_sink_t|trk_ctl_t)\b|\bstruct\s+synth\b")
BANNED_SINK = re.compile(r"\bsynth_t\b|\bstruct\s+synth\b")
QUALS = {"static", "const", "volatile", "register", "restrict", "__restrict", "__restrict__", "inline", "extern",
         "__inline", "__inline__", "_Thread_local"}
BASIC = {"unsigned", "signed", "long", "short", "int", "char", "float", "double", "void", "_Bool", "bool", "size_t",
         "uint8_t", "uint16_t", "uint32_t", "uint64_t", "int8_t", "int16_t", "int32_t", "int64_t", "uintptr_t",
         "intptr_t", "ptrdiff_t"}
NOT_DECL = KEYWORDS | {"goto", "case", "default", "break", "continue", "typedef", "_Static_assert", "asm",
                       "__asm__", "__attribute__", "__attribute"}
CALL_KEYWORDS = KEYWORDS | {"_Static_assert", "__attribute__", "__attribute", "__asm__", "asm", "__asm", "_Alignof",
                            "__alignof__", "__typeof__", "typeof", "defined", "volatile", "__volatile__", "_Alignas"}
CAST = re.compile(r"\(\s*(?P<t>(?:(?:const|volatile|unsigned|signed|struct|union|enum|long|short)\s+)*[A-Za-z_]\w*"
                  r"(?:\s+(?:const|volatile))*\s*(?:\*\s*(?:const\s*|volatile\s*|restrict\s*)*)*)\)"
                  r"\s*(?=[A-Za-z_(&*0-9])")
IDENT = re.compile(r"(?<![\w.])[A-Za-z_]\w*")
LITERAL_DEREF = re.compile(r"\*\s*\(\s*(?:volatile\s+|const\s+)*[A-Za-z_]\w*\s*\*\s*\)\s*\(?\s*"
                           r"(?:0[xX][0-9a-fA-F]+|\d+)")
ATTR = re.compile(r"\b__attribute(?:__)?\s*\(")


def directives_blanked(code):
    """code with every preprocessor line (its continuations too) blanked to spaces: offsets kept"""
    out = list(code)
    for m in re.finditer(r"(?m)^[ \t]*#(?:[^\n\\]|\\.|\\\n)*", code):
        for k in range(m.start(), m.end()):
            if out[k] != "\n":
                out[k] = " "
    return "".join(out)


def match_close(s, i, o="(", c=")"):
    """the index past the bracket closing the one at s[i]"""
    d = 0
    while i < len(s):
        d += (s[i] == o) - (s[i] == c)
        i += 1
        if d == 0:
            return i
    return len(s)


def match_open(s, i, o="(", c=")"):
    """the index of the bracket opening the one closing at s[i]"""
    d = 0
    while i >= 0:
        d += (s[i] == c) - (s[i] == o)
        if d == 0:
            return i
        i -= 1
    return 0


def back(s, i):
    """the index of the last non-blank character at or before s[i] (-1 if none)"""
    while i >= 0 and s[i].isspace():
        i -= 1
    return i


def bare(expr):
    """an expression with its enclosing parentheses stripped"""
    e = expr.strip()
    while e[:1] == "(" and match_close(e, 0) == len(e):
        e = e[1:-1].strip()
    return e


def no_attrs(s):
    """s with each __attribute__((...)) / __attribute((...)) and HOST_INSTR blanked (offsets kept)"""
    out = list(s)
    for m in ATTR.finditer(s):
        for k in range(m.start(), match_close(s, m.end() - 1)):
            out[k] = " " if out[k] != "\n" else "\n"
    s = "".join(out)
    return re.sub(r"\bHOST_INSTR\b", lambda m: " " * len(m.group(0)), s)


def parse_decl(stmt):
    """a declaration's declarators: [(name, info)] where info has ptr, dims, const (the object read-only), pconst
    (what it points at const), static, fnptr, type, init, decl; or None when the statement is no declaration"""
    stmt = no_attrs(stmt)
    m = re.match(r"\s*", stmt)
    i, spec, typed = m.end(), [], False
    while True:
        m = re.match(r"([A-Za-z_]\w*)\s*", stmt[i:])
        if not m:
            break
        t = m.group(1)
        if t in NOT_DECL:
            return None
        if t in QUALS:
            spec.append(t)
        elif t in BASIC:
            spec.append(t)
            typed = True
        elif t in ("struct", "union", "enum"):
            spec.append(t)
            i += m.end()
            m = re.match(r"([A-Za-z_]\w*)\s*", stmt[i:])
            if not m:
                return None
            spec.append(m.group(1))
            typed = True
        elif not typed:
            spec.append(t)
            typed = True
        else:
            break
        i += m.end()
    if not typed or i >= len(stmt) or not re.match(r"[*(A-Za-z_]", stmt[i]):
        return None
    if stmt[i] == "(" and not re.match(r"\(\s*\*", stmt[i:]):
        return None
    out = []
    for part in split_top(stmt[i:]):
        eq, k, depth = None, 0, 0
        while k < len(part):
            c = part[k]
            depth += c in "([{"
            depth -= c in ")]}"
            if c == "=" and depth == 0 and part[k + 1:k + 2] != "=" and (k == 0 or part[k - 1] not in "=!<>"):
                eq = k
                break
            k += 1
        decl = part if eq is None else part[:eq]
        fnptr = re.match(r"[\s*]*(?:const\s+)*\(\s*\*\s*(?:const\s+|restrict\s+)*([A-Za-z_]\w*)\s*\)", decl)
        fn = re.match(r"[\s*]*(?:(?:const|volatile|restrict)\s+)*([A-Za-z_]\w*)\s*\(", decl)
        if fn:                                      # a function's declarator: f(int a, ...)
            out.append((fn.group(1), {"ptr": False, "dims": 0, "const": True, "pconst": False, "fnptr": False,
                                      "static": "static" in spec, "type": " ".join(spec), "init": None,
                                      "decl": decl, "proto": True}))
            continue
        if fnptr:
            name, stars = fnptr.group(1), 1
        else:
            ids = [x for x in re.findall(r"[A-Za-z_]\w*", decl.split("[")[0]) if x not in QUALS]
            if not ids:
                continue
            name = ids[-1]
            stars = decl.split(name)[0].count("*")
        before = decl.split(name)[0]
        top_const = bool(re.search(r"\*\s*(?:\w+\s+)*const\b", before))
        sconst = "const" in spec
        if fnptr:                                   # a function pointer: const only as (*const f)(...)
            const = bool(re.search(r"\(\s*\*\s*const\b", decl))
        else:
            const = (sconst and not stars) or top_const and (stars == 0 or sconst)
        out.append((name, {"ptr": stars > 0 or bool(fnptr), "dims": decl.count("["), "const": const,
                           "pconst": sconst, "static": "static" in spec, "fnptr": bool(fnptr),
                           "type": " ".join(spec), "init": None if eq is None else part[eq + 1:], "decl": decl,
                           "proto": False}))
    return out or None


def statements(text, skip=()):
    """[(start, end)] each `;`-ended statement at its own depth in a block of code (one starts after a `{`, a `}`, a
    `;` or a `for (`); `skip` [(a, b)] spans left out"""
    out, pend, depth = [], [[0]], 0
    for i, c in enumerate(text):
        if c in "([{":
            depth += 1
            fresh = c == "{" or (c == "(" and re.search(r"\bfor\s*$", text[max(0, i - 8):i]))
            pend[depth:] = [[i + 1] if fresh else []]
        elif c in ")]}":
            if depth == 0:
                break
            depth -= 1
            del pend[depth + 1:]
            if c == "}":
                pend[depth].append(i + 1)
        elif c == ";":
            out += [(st, i) for st in pend[depth]]
            pend[depth] = [i + 1]
    return sorted(x for x in out if not any(a <= x[0] < b for a, b in skip))


def decls_in(text):
    """[(name, info, start, end)] every declaration in a block of code (a body or a macro's expansion)"""
    out = []
    inner = [(m.end(), match_close(text, m.end() - 1, "{", "}"))   # a struct's or a union's members are no locals
             for m in re.finditer(r"\b(?:struct|union)\s*\w*\s*\{", text)]
    for s, end in statements(text, inner):
        stmt = text[s:end]
        m = re.match(r"\s*(?:(?:const|volatile|static)\s+)*(?:struct|union)\s*(\w*)\s*\{", stmt)
        if m:                                       # union { f32 f; uint32_t i; } v;
            b1 = match_close(stmt, m.end() - 1, "{", "}")
            stmt = stmt[:m.end() - 1] + ("" if m.group(1) else " _anon ") + stmt[b1:]
        elif "{" in stmt and not re.search(r"=\s*\{", stmt):
            continue
        for name, info in parse_decl(stmt) or ():
            out.append((name, info, s, end))
    return out


def typedef_names(code):
    """the names a file's typedefs declare"""
    out = set()
    for m in re.finditer(r"\btypedef\b", code):
        i = m.end()
        b = re.match(r"\s*(?:struct|union|enum)\s*\w*\s*\{", code[i:])
        if b:
            i = match_close(code, i + b.end() - 1, "{", "}")
        decl = code[i:code.find(";", i)]
        f = re.search(r"\(\s*\*\s*([A-Za-z_]\w*)\s*\)", decl)
        if f:
            out.add(f.group(1))
            continue
        for part in split_top(re.sub(r"\[[^\]]*\]", "", decl)):
            ids = re.findall(r"[A-Za-z_]\w*", part)
            if ids:
                out.add(ids[-1])
    return out


def struct_body(code, typ):
    """the members' text of `typedef struct ... { } typ;`, or None"""
    for m in re.finditer(r"\btypedef\s+struct\s*\w*\s*\{", code):
        b1 = match_close(code, m.end() - 1, "{", "}")
        if re.match(r"\s*" + re.escape(typ) + r"\s*;", code[b1:]):
            return code[m.end():b1 - 1]
    return None


def marked(src, a, b):
    """1: the definition at flat[a:b] carries HOST_INSTR (the macro, or its bare __attribute spelling); the
    double-underscore spelling is reported as `__attribute__`"""
    seg = src.flat[a:b]
    if re.search(r"\bHOST_INSTR\b", seg):
        return True
    for m in re.finditer(r"\b(__attribute(?:__)?)\s*\(\(\s*section\s*\(", seg):
        raw = src.text[a + m.end():a + m.end() + 40]
        if raw.lstrip().startswith('"__HOST_INSTR,'):
            return True if m.group(1) == "__attribute" else "__attribute__"
    return False


class Src:
    """one file of the set in one view: its functions, macros, includes and top-level declarations"""

    def __init__(self, rel, text, objmacros, defines):
        self.rel, self.text = rel, text
        self.lines = text.split("\n")
        self.code = blank(text, defines, notes=[])
        self.flat = directives_blanked(self.code)
        self.balanced = self._balanced()
        self.funcs = {}
        if self.balanced:
            for name, (params, b0, b1) in functions(self.flat).items():
                p1 = self.flat.rfind(")", 0, b0)
                p0 = match_open(self.flat, p1)
                head0 = max(self.flat.rfind(";", 0, p0), self.flat.rfind("}", 0, p0)) + 1
                head = self.flat[head0:p0]
                static = bool(re.search(r"\bstatic\b", head)) or any(
                    "static" in objmacros.get(w, "") for w in re.findall(r"[A-Za-z_]\w*", head))
                self.funcs[name] = {"params": self.flat[p0 + 1:p1], "b0": b0, "b1": b1, "static": static, "p0": p0}
        self.macros = {}
        for m in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+(?P<n>[A-Za-z_]\w*)\((?P<p>[^)]*)\)"
                             r"(?P<b>(?:[^\n\\]|\\.|\\\n)*)", self.code):
            body = re.sub(r"\\\n", " ", m.group("b")).strip()
            self.macros.setdefault(m.group("n"), []).append(
                ([p.strip() for p in m.group("p").split(",") if p.strip()], body, line_of(self.code, m.start())))
        self.objm = {}
        for m in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+(?P<n>[A-Za-z_]\w*)(?![\w(])(?P<b>(?:[^\n\\]|\\.|\\\n)*)",
                             self.code):
            body = re.sub(r"\\\n", " ", m.group("b")).strip()
            if re.search(r"[A-Za-z_]", body):
                self.objm.setdefault(m.group("n"), []).append((body, line_of(self.code, m.start())))
        self.includes = []                           # (read from the text, on the lines the view keeps)
        for k, ln in enumerate(self.code.split("\n")):
            if re.match(r"[ \t]*#[ \t]*include\b", ln):
                m = re.search(r'#[ \t]*include[ \t]+"([^"]+)"', self.lines[k])
                if m:
                    self.includes.append(m.group(1))
        self.tops = self._tops()

    def _balanced(self):
        d = 0
        for c in self.flat:
            d += (c == "{") - (c == "}")
            if d < 0:
                return False
        return d == 0

    def _tops(self):
        """{name: [(info, start, end)]}: the file's top-level object declarations (no prototypes, no typedefs)"""
        code = list(self.flat)
        for f in self.funcs.values():               # a function's body: blanked, its head a statement of its own
            for k in range(f["b0"], f["b1"]):
                if code[k] != "\n":
                    code[k] = " "
            code[f["b1"] - 1] = ";"
        code = "".join(code)
        out, depth, start = {}, 0, 0
        for k, c in enumerate(code):
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
            elif c == ";" and depth == 0:
                stmt, a = code[start:k], start
                start = k + 1
                if re.search(r"\btypedef\b", stmt):
                    continue
                flat = re.sub(r"\b(struct|union|enum)\s*\{", r"\1 _anon {", no_attrs(stmt))   # struct { } au;
                while re.search(r"\{[^{}]*\}", flat):
                    flat = re.sub(r"\{[^{}]*\}", "", flat)
                for name, info in parse_decl(flat) or ():
                    if not info["proto"]:
                        out.setdefault(name, []).append((info, a, k))
        return out

    def line(self, offset):
        return line_of(self.flat, offset)


def object_macros(texts):
    """NAME -> body of every object-like macro (for a function's `static` hidden in one: FQ_INL, PULSE_AI)"""
    out = {}
    for t in texts:
        for m in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)(?![\w(])[ \t]*([^\n]*)", t):
            out[m.group(1)] = out.get(m.group(1), "") + " " + m.group(2)
    return out


_SRC = {}


def srcs_of(texts, defines, only=None):
    """{rel: Src} of the file set in one view. A Src is never changed once read, so one is kept for each (file, text,
    view, object macros): a lint run on a copy of the tree that differs in one file (tests/lint_voice_path_test.py's
    mutated tree, its fixtures' shared headers) reads again only what changed (`only`: those files alone)"""
    om = object_macros(texts.values())
    key = (tuple(sorted(defines.items())), tuple(sorted(om.items())))
    out = {}
    for rel, t in texts.items():
        if only is not None and rel not in only:
            continue
        k = (rel, t, key)
        if k not in _SRC:
            _SRC[k] = Src(rel, t, om, defines)
        out[rel] = _SRC[k]
    return out


def read_files(root, globs):
    texts = {}
    for g in globs:
        for p in sorted(Path(root).glob(g)):
            texts[p.relative_to(root).as_posix()] = p.read_text(errors="replace")
    return texts


class View:
    """rules 1-3 in one view of the file set"""

    def __init__(self, lint, label, defines, texts):
        self.lint, self.label = lint, label
        self.src = srcs_of(texts, defines)
        for s in self.src.values():
            if not s.balanced:
                self.fail(s.rel, 1, "(the file)", "machinery", "its braces do not balance in this view: a condition "
                          "the listed defines cannot decide keeps two arms that each open a body (csrc.py) -- decide "
                          "it (DEVICE_DEFINES) or give the arms one function head")
        self.types = set(BASIC)
        for s in self.src.values():
            self.types |= typedef_names(s.flat)
        self._incl, self.h1_proto = {}, {}
        self.h1 = self._h1_targets()
        self.plan_members()

    def fail(self, rel, ln, fn, rule, what):
        self.lint.fail(rel, ln, fn, rule, what, self.label)

    # ---- scope
    def visible_files(self, rel):
        """the file and the headers it includes, transitively (a piece of a .c file: that file's too)"""
        if rel in self._incl:
            return self._incl[rel]
        out, todo = [], [rel, *filter(None, (PIECE_OF.get(rel),))]
        while todo:
            r = todo.pop()
            if r in out or r not in self.src:
                continue
            out.append(r)
            for inc in self.src[r].includes:
                for d in [Path(r).parent.as_posix()] + list(INCLUDE_DIRS):
                    parts = []
                    for x in (Path(d) / inc).as_posix().split("/"):
                        if x == "..":
                            parts = parts[:-1]
                        elif x != ".":
                            parts.append(x)
                    cand = "/".join(parts)
                    if cand in self.src:
                        todo.append(cand)
                        break
        self._incl[rel] = out
        return out

    def resolve(self, rel, name):
        """[(file, func)] the definitions of `name` a call in `rel` sees"""
        vis = self.visible_files(rel)
        seen = [(r, name) for r in vis if name in self.src[r].funcs]
        for r, s in self.src.items():
            if r not in vis and r.endswith(".c") and name in s.funcs and not s.funcs[name]["static"]:
                seen.append((r, name))
        return seen

    def global_info(self, rel, name):
        """a file-scope object `name` as `rel` sees it: {const, ...}, or None (no such object). A visible declaration
        decides; else an external one in another .c file. Non-const if any declaration is"""
        decls = [i for r in self.visible_files(rel) for i, _, _ in self.src[r].tops.get(name, ())]
        if not decls:
            decls = [i for r, s in self.src.items() if r.endswith(".c")
                     for i, _, _ in s.tops.get(name, ()) if not i["static"]]
        if not decls:
            return None
        return {"const": all(d["const"] for d in decls), "pconst": all(d["pconst"] for d in decls),
                "ptr": any(d["ptr"] for d in decls), "dims": max(d["dims"] for d in decls)}

    def macro(self, rel, name):
        return [(r,) + m for r in self.visible_files(rel) for m in self.src[r].macros.get(name, ())]

    def objmacro(self, rel, name):
        return [(r, body, line) for r in self.visible_files(rel) for body, line in self.src[r].objm.get(name, ())]

    @staticmethod
    def expand(m, args):
        """a function-like macro's body with its arguments in place of its parameters"""
        _, params, body, _ = m
        exp = body
        if params and params[-1] == "...":
            exp = exp.replace("__VA_ARGS__", ", ".join(args[len(params) - 1:]))
            params = params[:-1]
        exp = re.sub(r"\s*##\s*", "##", exp)
        sub = dict(zip(params, [a.strip() for a in args]))
        exp = re.sub(r"#\s*([A-Za-z_]\w*)", lambda m: '""' if m.group(1) in sub else m.group(0), exp)
        exp = re.sub(r"[A-Za-z_]\w*", lambda m: sub.get(m.group(0), m.group(0)), exp)
        return exp.replace("##", "")

    def _h1_targets(self):
        """field -> [(file, function)] from each h1_inst_t initialiser, positional; the fields' prototypes"""
        rel, typ = H1_STRUCT
        out, s = {}, self.src.get(rel)
        body = struct_body(s.flat, typ) if s else None
        if body is None:
            return out
        fields = []
        for stmt in body.split(";"):
            for name, info in parse_decl(stmt) or ():
                fields.append(name)
                pm = re.search(r"\)\s*\((.*)\)\s*$", info["decl"], re.S) if info["fnptr"] else None
                if pm:
                    self.h1_proto[name] = pm.group(1)
        for r, src in self.src.items():
            for im in re.finditer(r"\b" + re.escape(typ) + r"\s+([A-Za-z_]\w*)\s*=\s*\{", src.flat):
                b0 = im.end() - 1
                vals = [v.strip() for v in split_top(src.flat[b0 + 1:match_close(src.flat, b0, "{", "}") - 1])]
                if len(vals) != len(fields):
                    self.fail(r, src.line(im.start()), im.group(1), "machinery", f"{len(vals)} values for {typ}'s "
                              f"{len(fields)} fields ({rel}): the lint reads the instruments' pointers by position")
                    continue
                for f, v in zip(fields, vals):
                    if re.fullmatch(r"[A-Za-z_]\w*", v):
                        out.setdefault(f, []).append((r, v))
        return out

    def plan_members(self):
        """rule 2: every pointer member of the plan's types points to const"""
        for rel, s in self.src.items():
            for typ in PLAN_TYPES:
                body = struct_body(s.flat, typ)
                if body is None:
                    continue
                at = s.flat.find(body)
                for a, b in statements(body):
                    for name, info in parse_decl(body[a:b]) or ():
                        if info["ptr"] and not info["pconst"]:
                            self.fail(rel, s.line(at + a + body[a:b].find(name)), typ, "rule 2",
                                      f"the member {name} is a pointer to non-const: a write through the plan would "
                                      f"compile (own 6)")

    # ---- one function's code
    def units(self, rel, fn, text, base, depth=0, line=None, stack=()):
        """[(text, line_or_None, base, macro)]: the body and every macro expansion in it, recursively (an object-like
        macro once a function: its expansion does not depend on where)"""
        out = [(text, line, base, stack[-1] if stack else None)]
        if depth > 8:
            return out
        for callee, args, at in calls(text):
            if callee in CALL_KEYWORDS or callee in stack:
                continue
            ms = self.macro(rel, callee)
            if not ms:
                continue
            ln = line if line is not None else self.src[rel].line(base + at)
            if len(ms) > 1:
                self.fail(rel, ln, fn, "machinery", f"the macro {callee} has {len(ms)} visible definitions "
                          f"({', '.join(f'{r}:{l}' for r, _, _, l in ms)}): the lint cannot tell which runs")
            out += self.units(rel, fn, "{" + self.expand(ms[-1], args) + ";}", None, depth + 1, ln, stack + (callee,))
        seen = set()
        for m in IDENT.finditer(text):
            n = m.group(0)
            if n in seen or n in stack or text[max(0, m.start() - 8):m.start()].rstrip().endswith("->"):
                continue
            seen.add(n)
            ms = self.objmacro(rel, n)
            if ms:
                ln = line if line is not None else self.src[rel].line(base + m.start())
                if len(ms) > 1:
                    self.fail(rel, ln, fn, "machinery", f"the macro {n} has {len(ms)} visible definitions "
                              f"({', '.join(f'{r}:{l}' for r, _, l in ms)}): the lint cannot tell which runs")
                out += self.units(rel, fn, "{" + ms[-1][1] + ";}", None, depth + 1, ln, stack + (n,))
        return out

    def scan(self, rel, fn, mode, inner):
        """check one function of a closure (mode 'voice' or 'sink'; inner: rule 2 holds a sink closure too); return
        [(file, callee)] it calls"""
        src = self.src[rel]
        f = src.funcs[fn]
        units = self.units(rel, fn, src.flat[f["b0"]:f["b1"]], f["b0"])

        def ln(u, at):
            return u[1] if u[1] is not None else src.line(u[2] + at)

        params = {}
        for p in split_top(f["params"]):
            d = parse_decl(p)
            if d:
                params[d[0][0]] = d[0][1]
        local, statics, inits = {}, {}, {}
        for u in units:
            for name, info, _, _ in decls_in(u[0]):
                if re.search(r"\bextern\b", info["type"]):
                    continue                        # a block-scope extern: the global itself
                (statics if info["static"] else local)[name] = info
                if info["init"] is not None:
                    inits.setdefault(name, []).append(info["init"])

        def info_of(name):
            return params.get(name) or local.get(name) or statics.get(name) or self.global_info(rel, name)

        def root(expr):
            """the name an expression's value comes from (casts, parentheses, & and * stripped), or None"""
            e = expr.strip()
            while True:
                e2 = e
                if CAST.match(e2):
                    e2 = CAST.sub("", e2, count=1).strip()
                if e2[:1] in "&*" and e2[:2] != "&&":
                    e2 = e2[1:].strip()
                if e2[:1] == "(" and match_close(e2, 0) == len(e2):
                    e2 = e2[1:-1].strip()
                if e2 == e:
                    break
                e = e2
            m = re.match(r"[A-Za-z_]\w*", e)
            return m.group(0) if m else None

        def plan_rooted(expr):
            n = root(expr)
            i = (params.get(n) or local.get(n)) if n else None
            return n if i and any(t in i["type"] for t in PLAN_TYPES) else None

        holds_plan = mode == "voice" or inner
        out = []
        for u in units:
            text = u[0]
            inargs = []                             # a function-like macro's arguments: read in its expansion, where
            for callee, _, at in calls(text):       # it uses them (FQ_PEAK's are not evaluated on the device)
                if callee not in CALL_KEYWORDS and not text[:at].rstrip().endswith(("->", ".")) and \
                        self.macro(rel, callee):
                    o = text.index("(", at)
                    inargs.append((o, match_close(text, o)))

            def masked(at):
                return any(a < at < b for a, b in inargs)

            # rule 1: the names
            for m in IDENT.finditer(text):
                n = m.group(0)
                if masked(m.start()) or n in local or n in params or n in CALL_KEYWORDS or n in QUALS or n in BASIC or \
                        text[max(0, m.start() - 8):m.start()].rstrip().endswith("->"):
                    continue
                if n in statics:
                    info, where = statics[n], "function scope"
                else:
                    info, where = self.global_info(rel, n), "file scope"
                if info is None or info["const"]:
                    continue
                self.lint.named(n, fn, rel, ln(u, m.start()), where, u[3], self.label, mode)
            for m in LITERAL_DEREF.finditer(text):
                if masked(m.start()):
                    continue
                self.fail(rel, ln(u, m.start()), fn, "rule 1", f"`{m.group(0)}`: an object at a literal address, which "
                          f"no name holds (a register or a fixed address is every core's)")
            for m in re.finditer(r"\b(?:__asm__|__asm|asm)\b", text):
                if masked(m.start()):
                    continue
                self.fail(rel, ln(u, m.start()), fn, "rule 1", "inline assembly in the closure: what it names is not C "
                          "the lint can read")
            # rule 2
            if mode == "voice":
                self.types_rule(rel, fn, u, ln, BANNED_VOICE, "the voice path sees the stretch's plan alone, through a "
                                "const synth_plan_t, and its own voice")
            elif inner and fn not in self.lint.plan_reasoned:
                self.types_rule(rel, fn, u, ln, BANNED_SINK, "a sink inner function takes its track's and its core's "
                                "state as the wrapper binds it (own 5)")
            # rule 3
            for m in CAST.finditer(text):
                t = m.group("t")
                if masked(m.start()) or "*" not in t or re.search(r"\bconst\b[^*]*\*", t):
                    continue
                n = root(text[m.end():m.end() + 200].split(";")[0])
                info = info_of(n) if n else None
                if info and (info["pconst"] or info["const"]) and (info["ptr"] or info["dims"]):
                    self.fail(rel, ln(u, m.start()), fn, "rule 3", f"a cast dropping const: ({t.strip()}) of {n}, "
                              f"declared const -- nothing the closure reads as const is written (own 6)")
            # a callee that is no bare name: the whole postfix expression before a `(` that follows a `)` or a `]`
            # -- (E)(...), f(a)(...), (E)[0](...), a[i](...). With its parentheses, casts, * and & stripped, a name
            # (f, fp) or a member (recv->m, (*recv).m) is read below as the call name(...) or recv->m(...) (blanked in
            # a copy of the same length, so the offsets hold) and held to the same checks as a plain one; anything
            # else (an index, a call's result, a conditional) is a pointer call POINTER_CALLS cannot list, and fails
            ctext, deref = list(text), {}
            for g0, g1 in self.paren_callees(text):
                if masked(g0):
                    continue
                a, b, cut = self.strip_callee(text, g0, g1)
                core = text[a:b]
                mm = re.fullmatch(r"(?:.*?(?:->|\.)\s*)?([A-Za-z_]\w*)", core, re.S)
                spelt = " ".join(text[g0:g1].split())
                if not mm or (mm.group(0) != mm.group(1) and not self.top_member(core)):
                    self.fail(rel, ln(u, g0), fn, "rule 1", f"a call through a pointer ({spelt}) the lint does not "
                              f"list (POINTER_CALLS): it cannot follow it, so it cannot read what it names")
                    continue
                for k in cut:
                    ctext[k] = " "
                deref[a + mm.start(1)] = spelt
            ctext = "".join(ctext)
            # calls: a name, or a member (its receiver the postfix expression before the arrow)
            for callee, args, at in calls(ctext):
                if callee in CALL_KEYWORDS or callee in QUALS or callee in self.types or masked(at):
                    continue                        # uint32_t (*clk)(void), float *const (*g)(int): declarations;
                                                    # (float)(x): a cast
                pre = ctext[:at].rstrip()
                member = pre.endswith("->") or (pre.endswith(".") and not pre.endswith(".."))
                if not member and self.macro(rel, callee):
                    continue                        # expanded: its own unit
                if mode == "sink" and SINK_NOT_FOLLOWED.match(callee):
                    continue
                if member or callee in local or callee in params or callee in statics or \
                        (self.global_info(rel, callee) is not None):
                    key = callee if member else self.pointer_key(callee, inits)
                    pc = POINTER_CALLS.get(key)
                    spelt = deref.get(at, f"{'->' if member else ''}{callee}")
                    if pc and pc[2] and not member:
                        self.fail(rel, ln(u, at), fn, "rule 1", f"a call through {spelt}, not a member of a {pc[2]}: "
                                  f"POINTER_CALLS follows {key} as ->{key} on a {pc[2]} only (it cannot see what "
                                  f"this pointer holds)")
                        continue
                    if pc and member and pc[2]:
                        e = len(pre) - (2 if pre.endswith("->") else 1)
                        recv = ctext[self.postfix_back(ctext, e):e].strip()
                        rb = bare(recv)
                        if not pre.endswith("->"):  # (*recv).m
                            rb = bare(rb[1:]) if rb.startswith("*") and not rb.startswith("**") else ""
                        rn = rb if re.fullmatch(r"[A-Za-z_]\w*", rb) else None
                        ri = (params.get(rn) or local.get(rn)) if rn else None
                        if not ri or not ri["ptr"] or not re.search(rf"\b{pc[2]}\b", ri["type"]):
                            self.fail(rel, ln(u, at), fn, "rule 1", f"a call through ->{callee} on a receiver not "
                                      f"declared a {pc[2]} pointer (`{recv}`): POINTER_CALLS follows ->{callee} on a "
                                      f"{pc[2]} only")
                            continue
                    if not pc:
                        self.fail(rel, ln(u, at), fn, "rule 1", f"a call through a pointer ({spelt}) the lint "
                                  f"does not list (POINTER_CALLS): it cannot follow it, so it cannot read what it "
                                  f"names")
                        continue
                    if pc[0] == "h1":
                        if holds_plan:
                            self.plan_args(rel, fn, f"->{callee}", self.h1_proto.get(pc[1], ""), args, u, at, ln,
                                           plan_rooted)
                        tg = self.h1.get(pc[1], ())
                        if not tg:
                            self.fail(rel, ln(u, at), fn, "machinery", f"the pointer call {callee}: no initialiser of "
                                      f"{H1_STRUCT[1]} gives its targets")
                        for r, v in tg:
                            if v == "0":
                                continue
                            if v not in self.src[r].funcs:
                                self.fail(r, 1, fn, "machinery", f"{H1_STRUCT[1]}'s {callee} is {v}, not defined in "
                                          f"{r}")
                                continue
                            out.append((r, v))
                    continue
                if callee.startswith(EXTERNAL_PREFIX) or callee in EXTERNAL:
                    continue
                defs = self.resolve(rel, callee)
                if not defs:
                    self.fail(rel, ln(u, at), fn, "rule 1", f"{callee} has no body in the file set and is not listed "
                              f"as external with its reason (EXTERNAL): the lint cannot read what it names")
                    continue
                if len(defs) > 1:
                    self.fail(rel, ln(u, at), fn, "machinery", f"{callee} has {len(defs)} visible definitions "
                              f"({', '.join(r for r, _ in defs)}): the lint cannot tell which one runs")
                    continue
                r, name = defs[0]
                if holds_plan:
                    self.plan_args(rel, fn, callee, self.src[r].funcs[name]["params"], args, u, at, ln, plan_rooted)
                out.append((r, name))
        if mode == "voice":
            u = (f["params"], None, f["p0"] + 1, None)
            self.types_rule(rel, fn, u, ln, BANNED_VOICE, "the voice path sees the stretch's plan alone, through a "
                            "const synth_plan_t, and its own voice")
        elif inner and fn not in self.lint.plan_reasoned:
            self.types_rule(rel, fn, (f["params"], None, f["p0"] + 1, None), ln, BANNED_SINK,
                            "a sink inner function takes its track's and its core's state as the wrapper binds it "
                            "(own 5)")
        return out

    # ---- callees in parentheses
    CONTROL = ("if", "while", "for", "switch")
    NOT_CALLED = ("sizeof", "_Alignof", "__alignof__", "__typeof__", "typeof", "defined", "__attribute__",
                  "__attribute", "asm", "__asm__", "__asm", "_Static_assert", "_Alignas", "volatile", "__volatile__")
    # a word a group after which is no argument list of that word: a control head, sizeof's, a keyword, a type
    NOT_POSTFIX = frozenset(CONTROL) | frozenset(NOT_CALLED) | KEYWORDS | {"else", "do", "return", "case"} | QUALS \
        | BASIC

    def is_type(self, inner):
        """1: the whole of a parenthesised text is a type name (a cast's): (float), (const int16_t *),
        (void (*)(int)) -- never ((void (*)(int))fp), a cast's operand being an expression"""
        t = inner.strip()
        m = re.match(r"((?:(?:const|volatile|unsigned|signed|struct|union|enum|long|short)\s+)*)([A-Za-z_]\w*)"
                     r"((?:\s+(?:const|volatile))*\s*(?:\*\s*(?:(?:const|volatile|restrict)\s*)*)*)", t)
        if not m:
            return False
        rest = t[m.end():].strip()
        if rest:                                    # an abstract function/array pointer declarator: (*)(...), (*)[n]
            d = re.match(r"\(\s*(?:\*\s*(?:(?:const|volatile|restrict)\s*)*)+\)\s*", rest)
            if not d:
                return False
            rest = rest[d.end():]
            if not rest:
                return False
            while rest:
                if rest[0] not in "([":
                    return False
                rest = rest[match_close(rest, 0, rest[0], ")" if rest[0] == "(" else "]"):].lstrip()
            return True
        return m.group(2) in self.types or m.group(1).strip() != "" or "*" in m.group(3)

    def group_role(self, text, g0):
        """what the parenthesised group opening at text[g0] is: 'cast', 'control' (an if/while/for/switch head),
        'decl' (a declarator: uint32_t (*clk)), 'other' (sizeof's, __attribute__'s ...), 'args' (a call's argument
        list) or 'callee' (an expression, which a following `(` calls)"""
        k = match_close(text, g0) - 1
        if self.is_type(text[g0 + 1:k]):
            return "cast"
        j = back(text, g0 - 1)
        if j < 0:
            return "callee"
        if text[j].isalnum() or text[j] == "_":
            w = re.search(r"[A-Za-z_]\w*$", text[:j + 1])
            w = w.group(0) if w else ""
            if w in self.CONTROL:
                return "control"
            if w in self.NOT_CALLED:
                return "other"
            if w in ("else", "do", "return", "case"):
                return "callee"
            if w in self.types or w in QUALS or w in BASIC or \
                    re.search(r"\b(?:struct|union|enum)\s+$", text[:j + 1 - len(w)]):
                return "decl"
            return "args"                           # f(a): a call's arguments (a number: not C we read)
        if text[j] == ")":
            return "callee" if self.group_role(text, match_open(text, j)) in ("control", "cast") else "args"
        if text[j] == "]":
            return "args"
        if text[j] == "*":                          # float *(*g)(int), (float *(*)(int))0: a declarator after a
            k = j                                   # type's *; n * (f)(x): a callee
            while k >= 0:
                k = back(text, k)
                if k >= 0 and text[k] == "*":
                    k -= 1
                    continue
                q = re.search(r"\b(?:const|volatile|restrict|__restrict__|__restrict)$", text[:k + 1])
                if not q:
                    break
                k = q.start() - 1
            if k >= 0 and (text[k].isalnum() or text[k] == "_"):
                w = re.search(r"[A-Za-z_]\w*$", text[:k + 1]).group(0)
                if w in self.types or w in BASIC or re.search(r"\b(?:struct|union|enum)\s+$", text[:k + 1 - len(w)]):
                    return "decl"
        return "callee"

    def paren_callees(self, text):
        """(start, end) of each callee expression a `(` calls after a `)` or a `]`: the group (E) of (E)(...), or
        the whole postfix expression before the `(` -- f(a) of f(a)(...), (E)(a) of (E)(a)(...), (E)[0] or a[i][j]
        of their calls. (A name's own call, f(...) or r->m(...), is the calls loop's.)"""
        for o in (i for i, c in enumerate(text) if c == "("):
            k = back(text, o - 1)
            if k < 0 or text[k] not in ")]":
                continue
            if text[k] == "]":                      # an index called: a[i](...), (E)[0](...) -- never a declarator
                yield self.postfix_back(text, k + 1), k + 1
                continue
            g0 = match_open(text, k)
            role = self.group_role(text, g0)
            if role == "callee":
                yield g0, k + 1
            elif role == "args":
                yield self.postfix_back(text, k + 1), k + 1

    def strip_callee(self, text, a, b):
        """a callee expression text[a:b] with its enclosing parentheses, casts, * and & stripped: (a, b, [the offsets
        cut]) -- ((void (*)(void *))fp) is fp"""
        cut = []
        while True:
            while a < b and text[a].isspace():
                a += 1
            while b > a and text[b - 1].isspace():
                b -= 1
            if a < b and text[a] == "(" and match_close(text, a) == b:
                cut += [a, b - 1]
                a, b = a + 1, b - 1
            elif a < b and text[a] == "(" and match_close(text, a) < b and \
                    self.is_type(text[a + 1:match_close(text, a) - 1]):
                k = match_close(text, a)
                cut += range(a, k)
                a = k
            elif a < b and text[a] in "*&" and text[a:a + 2] != "&&":
                cut.append(a)
                a += 1
            else:
                return a, b, cut

    @staticmethod
    def top_member(core):
        """1: a callee is a postfix member expression (recv->m, (*recv).m, a[i].m): no operator outside brackets"""
        flat, d = [], 0
        for c in core:
            if c in "([":
                d += 1
                if d == 1:
                    flat.append(c)
            elif c in ")]":
                d -= 1
                if d == 0:
                    flat.append(c)
            elif d == 0:
                flat.append(c)
        return re.fullmatch(r"(?:[\w\s.]|->|\(\)|\[\])*", "".join(flat)) is not None

    @staticmethod
    def pointer_key(name, inits):
        """the POINTER_CALLS key a call through `name` is followed by: a local's bare initialiser
        (`uint32_t (*clk)(void) = clock_of`), else the name"""
        for i in inits.get(name, ()):
            m = re.fullmatch(r"\s*([A-Za-z_]\w*)\s*", i)
            if m:
                return m.group(1)
        return name

    def types_rule(self, rel, fn, u, ln, banned, why):
        """rule 2 on one unit: the banned types, and every plan type const (in the voice path, or a sink inner)"""
        text = u[0]
        for m in banned.finditer(text):
            self.fail(rel, ln(u, m.start()), fn, "rule 2", f"{m.group(0)} in the closure: {why} (own 6)")
        for m in re.finditer(r"\b(?:" + "|".join(PLAN_TYPES) + r")\b", text):
            pre, post = text[:m.start()].rstrip(), text[m.end():].lstrip()
            if re.search(r"\b(?:sizeof|_Alignof|__alignof__)\s*\(\s*$", pre) or \
                    re.search(r"\bconst(?:\s+volatile)?$", pre) or post.startswith("const"):
                continue
            self.fail(rel, ln(u, m.start()), fn, "rule 2", f"a non-const {m.group(0)}: the plan is read-only in the "
                      f"closure (own 6)")

    def plan_args(self, rel, fn, callee, ptext, args, u, at, ln, plan_rooted):
        """rule 2: the plan handed to a non-const pointer parameter"""
        pinfo = []
        for p in split_top(ptext):
            d = parse_decl(p)
            pinfo.append(d[0][1] if d else None)
        for i, a in enumerate(args):
            pi = pinfo[i] if i < len(pinfo) else None
            n = plan_rooted(a)
            if n and pi and (pi["ptr"] or pi["dims"]) and not pi["pconst"] and not pi["fnptr"]:
                self.fail(rel, ln(u, at), fn, "rule 2", f"the plan ({a.strip()}) handed to {callee}()'s non-const "
                          f"pointer parameter: a write there compiles with a warning alone (own 6)")

    def postfix_back(self, text, end):
        """the start of the postfix expression ending at text[:end] (a callee, a member call's receiver): a name or
        a member chain (a->b.c) with its indexes [..] and argument lists (..) -- f(a), a[0](b), (E)(a)(b) -- or a
        parenthesised group (E) at its head. An argument list is a group after a name that is no keyword or type,
        after a `]`, or after a group that is itself a callee or a call (never after an if's head or a cast)."""
        j = back(text, end - 1)
        while j >= 0:
            c = text[j]
            if c == "]":
                j = back(text, match_open(text, j, "[", "]") - 1)
                continue
            if c == ")":
                o = match_open(text, j)
                k = back(text, o - 1)
                if k >= 0 and (text[k] == "]" or (text[k] == ")" and
                                                 self.group_role(text, match_open(text, k)) in ("callee", "args"))):
                    j = k                           # a[0](b), (E)(a), f(a)(b): the argument list of what precedes
                    continue
                if k >= 0 and (text[k].isalnum() or text[k] == "_"):
                    w = re.search(r"[A-Za-z_]\w*$", text[:k + 1]).group(0)
                    if w not in self.NOT_POSTFIX and w not in self.types:
                        j = k                       # f(a): the name's argument list
                        continue
                return o                            # (E): the head
            if c.isalnum() or c == "_":
                while j >= 0 and (text[j].isalnum() or text[j] == "_"):
                    j -= 1
                k = back(text, j)
                if k >= 1 and text[k - 1:k + 1] == "->":
                    j = back(text, k - 2)
                    continue
                if k >= 0 and text[k] == "." and not (k >= 1 and text[k - 1] == "."):
                    j = back(text, k - 1)
                    continue
            return j + 1
        return 0

    def closure(self, roots, mode, inner=False):
        todo, done = [], set()
        for r in roots:
            defs = [(rel, r) for rel, s in self.src.items() if r in s.funcs]
            if not defs:
                self.fail("app/dsp/synth.c", 1, r, "machinery", f"the root {r} is not defined in the file set: the "
                          f"lint cannot read its closure -- it is gone, renamed, or no longer in the shape it reads")
            todo += [(d, mode, inner) for d in defs]
        while todo:
            key, m, inn = todo.pop()
            if key in done:
                continue
            done.add(key)
            todo += [(c, m, inn) for c in self.scan(key[0], key[1], m, inn)]
        return done


class Lint:
    def __init__(self, root, voice_roots=VOICE_ROOTS, sink_roots=SINK_ROOTS, reasoned=REASONED,
                 plan_reasoned=PLAN_REASONED, host_data=HOST_DATA, reasoned_closure=None):
        self.root = Path(root)
        self.reasoned_closure = REASONED_CLOSURE if reasoned_closure is None else dict(reasoned_closure)
        self.voice_roots, self.sink_roots = voice_roots, sink_roots
        self.reasoned = {}
        self.plan_reasoned = {f: why for f, why, _ in plan_reasoned}
        self.host_data = dict(host_data)
        self.findings, self.waived, self.texts = [], 0, {}
        self.hits = {}                               # (name, fn) -> [(rel, line, where, macro, view, mode)]
        self.closures = {}
        for name, fns, why, until in reasoned:
            if not why.strip() or until not in UNTIL:
                self.fail("tools/lint_voice_path.py", 1, "REASONED", "rule 1", f"{name}'s entry wants a reason and an "
                          f"`until` of {', '.join(str(x) for x in UNTIL)} (the task that removes it)")
            for f in fns:
                self.reasoned[(name, f)] = why

    def fail(self, rel, ln, fn, rule, what, view=""):
        p = self.root / rel
        if rel not in self.texts:
            self.texts[rel] = p.read_text(errors="replace").split("\n") if p.is_file() else []
        lines = self.texts[rel]
        line = lines[ln - 1] if 0 < ln <= len(lines) else ""
        w = WAIVER.search(line)
        if w:
            if w.group("why").strip().lstrip("-").strip():
                self.waived += 1
                return
            what = "a lint_vp waiver with no reason: say why (" + what + ")"
        f = f"{rel}:{ln}: {fn}: {rule}: {what}"
        if f not in self.findings and f + f" [{view}]" not in self.findings:
            self.findings.append(f + (f" [{view}]" if view else ""))

    def named(self, name, fn, rel, line, where, macro, view, mode):
        self.hits.setdefault((name, fn), []).append((rel, line, where, macro, view, mode))

    def run(self):
        texts = read_files(self.root, FILES)
        dev = None
        for label, defines in VIEWS:
            v = View(self, label, defines, texts)
            dev = dev or v.src
            self.closures[(label, "voice")] = v.closure(self.voice_roots, "voice")
            for r in self.sink_roots:
                self.closures.setdefault((label, "sink"), set()).update(
                    v.closure((r,), "sink", inner=r not in SINK_WRAPPERS))
        self.rule1()
        self.stale_plan()
        self.rule4(read_files(self.root, HOST_FILES), dev)
        return self.closures.get(("", "voice"), set()), self.closures.get(("", "sink"), set())

    def rule1(self):
        for (name, fn), hits in sorted(self.hits.items()):
            only = self.reasoned_closure.get(name)
            if (name, fn) in self.reasoned:
                if not only:
                    continue
                hits = [h for h in hits if h[5] != only]  # (the entry excuses its own closure's hits alone)
                listed = f": REASONED lists it in {fn} for the {'sink stage' if only == 'sink' else 'voice path'} only"
            else:
                other = [f for (n, f) in self.reasoned if n == name]
                listed = f": REASONED lists it in {', '.join(other)} only" if other else ""
            seen = set()
            for rel, line, where, macro, view, mode in hits:  # (every line: a waiver holds its own line only)
                if (rel, line) in seen:
                    continue
                seen.add((rel, line))
                path = "the voice path" if mode == "voice" else "the sink stage"
                via = f" (through the macro {macro})" if macro else ""
                self.fail(rel, line, fn, "rule 1", f"names {name}, a non-const object at {where}{via}, in "
                          f"{path}{listed} -- what a render owns reaches it through its parameters (own 6)", view)
        for (name, fn) in self.reasoned:
            if (name, fn) not in self.hits:
                self.fail("tools/lint_voice_path.py", 1, "REASONED", "rule 1", f"{name} in {fn}: no closure's {fn} "
                          f"names it in any view -- the entry is stale: delete it (the task that moved {name} does)")

    def stale_plan(self):
        every = set().union(*self.closures.values()) if self.closures else set()
        for f in self.plan_reasoned:
            if not any(fn == f for _, fn in every):
                self.fail("tools/lint_voice_path.py", 1, "PLAN_REASONED", "rule 2", f"{f} is in no closure: the entry "
                          f"is stale")

    # ---- rule 4
    def definitions(self, texts, defines, label, srcs=None):
        """{(file, function or None, name): (rel, line, marked, const)}: the file- and function-scope object
        definitions of app/dsp in one view (`srcs`: that view's files, read already)"""
        view = srcs_of(texts, defines, only=[r for r in texts if not (srcs and r in srcs)])
        out = {}
        for rel in texts:
            s = srcs[rel] if srcs and rel in srcs else view[rel]
            if not s.balanced:
                self.fail(rel, 1, "(the file)", "rule 4", "its braces do not balance in this view: rule 4 cannot read "
                          "its definitions", label)
                continue
            for name, decls in s.tops.items():
                for info, a, b in decls:
                    if re.search(r"\bextern\b", info["type"]):
                        continue
                    out[(rel, None, name)] = (rel, s.line(a + len(s.flat[a:b]) - len(s.flat[a:b].lstrip())),
                                              marked(s, a, b), info["const"])
            for fn, f in s.funcs.items():
                body = s.flat[f["b0"]:f["b1"]]
                for name, info, a, b in decls_in(body):
                    if info["static"] and not re.search(r"\bextern\b", info["type"]):
                        a0 = f["b0"] + a + len(body[a:b]) - len(body[a:b].lstrip())
                        out[(rel, fn, name)] = (rel, s.line(a0), marked(s, f["b0"] + a, f["b0"] + b), info["const"])
        return out

    def rule4(self, texts, srcs=None):
        dev = self.definitions(texts, DEVICE_DEFINES, "", srcs)
        for key, (rel, line, mk, _) in dev.items():
            if mk:
                self.fail(rel, line, key[1] or "(file scope)", "rule 4", f"{key[2]} is defined in the device's view "
                          f"and carries HOST_INSTR: it is no host-only object, and the mark would hide it from the "
                          f"audit (own 6)")
        seen, data = set(), set()
        for label, defines in HOST_VIEWS:
            for key, (rel, line, mk, const) in self.definitions(texts, defines, label).items():
                where, name = key[1] or "(file scope)", key[2]
                if key in seen or (const and key not in dev):
                    continue
                seen.add(key)
                if key in dev:
                    if mk:
                        self.fail(rel, line, where, "rule 4", f"{name} carries HOST_INSTR but the device's view "
                                  f"defines it too (a #ifdef PLAT_HOST ... #else pair): it is no host-only object, and "
                                  f"the mark would hide it from the audit (own 6)", label)
                elif name in self.host_data:
                    data.add(name)
                    if mk:
                        self.fail(rel, line, where, "rule 4", f"{name} is HOST_DATA (host-only render data, in the "
                                  f"audit's checked range) and carries HOST_INSTR", label)
                elif mk is not True:
                    spelt = " (`__attribute__((section(\"__HOST_INSTR,...` is no mark: the host's unity build " \
                            "defines __attribute__ away -- spell HOST_INSTR)" if mk == "__attribute__" else ""
                    self.fail(rel, line, where, "rule 4", f"{name} is defined only on the host ({label}) and is not "
                              f"HOST_INSTR{spelt}: mark instrumentation HOST_INSTR (audit.h), or list host-only render "
                              f"data in HOST_DATA with its reason (own 6)", label)
        for name in self.host_data:
            if name not in data:
                self.fail("tools/lint_voice_path.py", 1, "HOST_DATA", "rule 4", f"{name}: no host view defines it "
                          f"host-only -- the entry is stale: delete it")


def run(root, voice_roots=VOICE_ROOTS, sink_roots=SINK_ROOTS, reasoned=REASONED, plan_reasoned=PLAN_REASONED,
        host_data=HOST_DATA, reasoned_closure=None):
    lint = Lint(root, voice_roots, sink_roots, reasoned, plan_reasoned, host_data, reasoned_closure)
    v, s = lint.run()
    if lint.findings:
        for f in lint.findings:
            print(f)
        return 1
    print(f"The voice path: {len(v)} function(s) from {', '.join(lint.voice_roots)}, the sink stage: {len(s)} from "
          f"{', '.join(lint.sink_roots)}; in {len(VIEWS)} views no mutable object named but REASONED's "
          f"{len(lint.reasoned)} (name, function) pairs, the plan const, no const dropped; app/dsp's host-only state "
          f"marked in {len(HOST_VIEWS)} host views ({lint.waived} waived).")
    return 0


def main(argv):
    args = list(argv)
    root = ROOT
    if args[:1] == ["--root"]:
        if len(args) < 2:
            print("lint_voice_path: --root wants a directory")
            return 1
        root = Path(args[1]).resolve()
    return run(root)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
